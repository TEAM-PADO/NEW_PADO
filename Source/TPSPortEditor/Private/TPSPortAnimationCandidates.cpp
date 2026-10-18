#include "TPSPortAnimationLibrary.h"
#include "BoolColumn.h"
#include "Chooser.h"
#include "FloatRangeColumn.h"
#include "ObjectChooser_Asset.h"

#include "Animation/AnimSequence.h"
#include "Dom/JsonObject.h"
#include "PoseSearch/PoseSearchDatabase.h"
#include "PoseSearch/PoseSearchDerivedData.h"
#include "PoseSearch/PoseSearchIndex.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

namespace
{
FString CandidateJson(const TSharedRef<FJsonObject>& Object)
{
    FString Text;
    FJsonSerializer::Serialize(Object, TJsonWriterFactory<>::Create(&Text));
    return Text;
}
}

FString UTPSPortAnimationLibrary::AppendLocomotionCandidates(UPoseSearchDatabase* Database,
    const TArray<UAnimSequence*>& Sequences, int32 TemplateIndex)
{
    auto Report = MakeShared<FJsonObject>();
    Report->SetBoolField(TEXT("success"), false);
    auto Fail = [&](const TCHAR* Message) { Report->SetStringField(TEXT("error"), Message); return CandidateJson(Report); };
    if (!IsInGameThread() || !Database || !Database->Schema || Sequences.IsEmpty()
        || !Database->GetPathName().StartsWith(TEXT("/Game/PADO/GASP/Characters/UEFN_Mannequin/Animations/MotionMatchingData/Databases/")))
        return Fail(TEXT("Expected a reviewed locomotion database and a nonempty candidate list."));
    const FPoseSearchDatabaseAnimationAsset* Template = Database->GetDatabaseAnimationAsset(TemplateIndex);
    if (!Template || !Template->bEnabled || Template->BranchInId != 0)
        return Fail(TEXT("Expected an enabled, manually authored template row."));
    const FPoseSearchDatabaseAnimationAsset Settings = *Template;
    TSet<const UObject*> Existing;
    for (int32 I = 0; I < Database->GetNumAnimationAssets(); ++I) Existing.Add(Database->GetAnimationAsset(I));
    TArray<FPoseSearchDatabaseAnimationAsset> Additions;
    for (UAnimSequence* Sequence : Sequences)
    {
        if (!IsValid(Sequence) || !Sequence->GetName().StartsWith(TEXT("M_Neutral_"))
            || !Sequence->GetPathName().StartsWith(TEXT("/Game/PADO/GASP/Characters/UEFN_Mannequin/Animations/"))
            || Sequence->IsValidAdditive() || Sequence->GetPlayLength() <= 0.3f || Existing.Contains(Sequence))
            return Fail(TEXT("Candidate is invalid, additive, too short, duplicated or outside the reviewed Neutral library."));
        FPoseSearchDatabaseAnimationAsset Entry = Settings;
        Entry.AnimAsset = Sequence;
        Entry.SamplingRange = FFloatInterval(0.f, 0.f);
        Entry.BranchInId = 0;
        if (!Entry.IsSkeletonCompatible(Database->Schema) || !Entry.IsMirrorOptionCompatible(Database->Schema))
            return Fail(TEXT("Candidate is incompatible with this database's skeleton or mirroring."));
        Additions.Add(Entry);
        Existing.Add(Sequence);
    }
    const int32 Before = Database->GetNumAnimationAssets();
    Database->Modify();
    for (const auto& Entry : Additions) Database->AddAnimationAsset(Entry);
    Database->PostEditChange();
    Database->MarkPackageDirty();
    Report->SetBoolField(TEXT("success"), true);
    Report->SetStringField(TEXT("database"), Database->GetPathName());
    Report->SetNumberField(TEXT("before"), Before);
    Report->SetNumberField(TEXT("added"), Additions.Num());
    Report->SetNumberField(TEXT("after"), Database->GetNumAnimationAssets());
    return CandidateJson(Report);
}

FString UTPSPortAnimationLibrary::MatchSourceDatabaseCandidates(UPoseSearchDatabase* Database,
    const TArray<UAnimationAsset*>& SourceOrder, const TArray<UAnimSequence*>& RemovableExtras, bool bDryRun)
{
    auto Report = MakeShared<FJsonObject>();
    Report->SetBoolField(TEXT("success"), false);
    auto Fail = [&](const TCHAR* Message) { Report->SetStringField(TEXT("error"), Message); return CandidateJson(Report); };
    if (!IsInGameThread() || !Database || SourceOrder.IsEmpty()
        || !Database->GetPathName().StartsWith(TEXT("/Game/PADO/GASP/Characters/UEFN_Mannequin/Animations/MotionMatchingData/")))
        return Fail(TEXT("Expected a PADO locomotion database and source candidates."));
    TArray<FPoseSearchDatabaseAnimationAsset> Rows;
    TSet<int32> Used;
    for (UAnimationAsset* Asset : SourceOrder)
    {
        if (!Asset) return Fail(TEXT("Missing source animation."));
        int32 Found = INDEX_NONE;
        for (int32 I = 0; I < Database->GetNumAnimationAssets(); ++I)
            if (!Used.Contains(I) && Database->GetAnimationAsset(I) == Asset) { Found = I; break; }
        if (Found == INDEX_NONE) return Fail(TEXT("Source candidate missing from current database."));
        Used.Add(Found);
        Rows.Add(*Database->GetDatabaseAnimationAsset(Found));
    }
    int32 Removed = 0;
    bool bChanged = Rows.Num() != Database->GetNumAnimationAssets();
    for (int32 I = 0; I < Database->GetNumAnimationAssets(); ++I)
    {
        if (!Used.Contains(I))
        {
            if (!RemovableExtras.Contains(Cast<UAnimSequence>(Database->GetAnimationAsset(I))))
                return Fail(TEXT("Unexpected extra candidate; refusing to remove it."));
            ++Removed;
        }
        if (SourceOrder.IsValidIndex(I) && SourceOrder[I] != Database->GetAnimationAsset(I)) bChanged = true;
    }
    const int32 Before = Database->GetNumAnimationAssets();
    if (bChanged && !bDryRun)
    {
        Database->Modify();
        for (int32 I = Before - 1; I >= 0; --I) Database->RemoveAnimationAssetAt(I);
        for (const auto& Row : Rows) Database->AddAnimationAsset(Row);
        Database->PostEditChange();
        Database->MarkPackageDirty();
    }
    Report->SetBoolField(TEXT("success"), true);
    Report->SetBoolField(TEXT("changed"), bChanged);
    Report->SetBoolField(TEXT("dry_run"), bDryRun);
    Report->SetStringField(TEXT("database"), Database->GetPathName());
    Report->SetNumberField(TEXT("before"), Before);
    Report->SetNumberField(TEXT("removed"), Removed);
    Report->SetNumberField(TEXT("after"), Rows.Num());
    return CandidateJson(Report);
}

FString UTPSPortAnimationLibrary::VerifyPoseSearchIndex(UPoseSearchDatabase* Database)
{
    auto Report = MakeShared<FJsonObject>();
    Report->SetBoolField(TEXT("success"), false);
    if (!IsInGameThread() || !Database || !Database->Schema) return CandidateJson(Report);
    using namespace UE::PoseSearch;
    if (FAsyncPoseSearchDatabasesManagement::RequestAsyncBuildIndex(Database,
        ERequestAsyncBuildFlag::NewRequest | ERequestAsyncBuildFlag::WaitForCompletion) != EAsyncBuildIndexResult::Success)
        return CandidateJson(Report);
    const FSearchIndex& Index = Database->GetSearchIndex();
    TArray<TSharedPtr<FJsonValue>> Entries;
    bool bAllIndexed = true;
    for (int32 I = 0; I < Database->GetNumAnimationAssets(); ++I)
    {
        int32 Poses = 0;
        for (const FSearchIndexAsset& Asset : Index.Assets)
            if (Asset.GetSourceAssetIdx() == I) Poses += Asset.GetNumPoses();
        auto Entry = MakeShared<FJsonObject>();
        Entry->SetStringField(TEXT("animation"), GetPathNameSafe(Database->GetAnimationAsset(I)));
        Entry->SetNumberField(TEXT("poses"), Poses);
        Entries.Add(MakeShared<FJsonValueObject>(Entry));
        if (Database->GetDatabaseAnimationAsset(I)->bEnabled && Poses <= 0) bAllIndexed = false;
    }
    Report->SetBoolField(TEXT("success"), bAllIndexed && Index.GetNumPoses() > 0);
    Report->SetStringField(TEXT("database"), Database->GetPathName());
    Report->SetNumberField(TEXT("poses"), Index.GetNumPoses());
    Report->SetArrayField(TEXT("entries"), Entries);
    return CandidateJson(Report);
}

bool UTPSPortAnimationLibrary::RemoveGatedDatabaseChooserRow(UChooserTable* Parent, UChooserTable* Branch, FName Predicate)
{
    if (!IsInGameThread() || !Parent || !Branch || Predicate.IsNone() || Parent->ResultsStructs.Num() < 2
        || Parent->ColumnsStructs.Num() != 2) return false;
    const int32 Row = Parent->ResultsStructs.Num() - 1;
    const auto* Result = Parent->ResultsStructs[Row].GetPtr<FEvaluateChooser>();
    const auto* LOD = Parent->ColumnsStructs[0].GetPtr<FFloatRangeColumn>();
    const auto* Gate = Parent->ColumnsStructs[1].GetPtr<FBoolColumn>();
    const auto* Input = Gate ? Gate->InputValue.GetPtr<FBoolContextProperty>() : nullptr;
    if (!Result || Result->Chooser != Branch || !LOD || LOD->RowValues.Num() != Row + 1
        || !Gate || !Input || Input->Binding.ContextIndex != 0
        || Input->Binding.PropertyBindingChain != TArray<FName>{Predicate}
        || Gate->RowValuesWithAny.Num() != Row + 1 || Parent->DisabledRows.Num() != Row + 1) return false;
    for (int32 I = 0; I < Row; ++I)
        if (Gate->RowValuesWithAny[I] != EBoolColumnCellValue::MatchFalse) return false;
    if (Gate->RowValuesWithAny[Row] != EBoolColumnCellValue::MatchTrue
        || !LOD->RowValues[Row].bNoMin || !LOD->RowValues[Row].bNoMax) return false;
    Parent->Modify();
    Parent->ColumnsStructs[0].GetMutable<FFloatRangeColumn>().SetNumRows(Row);
    Parent->ColumnsStructs.RemoveAt(1);
    Parent->ResultsStructs.RemoveAt(Row);
    Parent->DisabledRows.RemoveAt(Row);
    Parent->Compile(true);
    Parent->PopulateCookedData(false);
    Parent->MarkPackageDirty();
    return true;
}
