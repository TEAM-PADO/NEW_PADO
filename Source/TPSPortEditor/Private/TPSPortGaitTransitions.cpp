#include "TPSPortAnimationLibrary.h"

#include "TPSAnimInstance.h"
#include "BoolColumn.h"
#include "Chooser.h"
#include "ObjectChooser_Asset.h"
#include "PoseSearch/PoseSearchDatabase.h"
#include "PoseSearch/PoseSearchNormalizationSet.h"
#include "ScopedTransaction.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

namespace
{
UChooserTable* FindLoopTable(UChooserTable* Table, const UPoseSearchDatabase* Loops, int32& Row)
{
    for (int32 Index = 0; Index < Table->ResultsStructs.Num(); ++Index)
    {
        const FInstancedStruct& Result = Table->ResultsStructs[Index];
        if (const auto* Asset = Result.GetPtr<FAssetChooser>(); Asset && Asset->Asset == Loops)
        { Row = Index; return Table; }
        if (const auto* Nested = Result.GetPtr<FNestedChooser>(); Nested && Nested->Chooser)
            if (UChooserTable* Found = FindLoopTable(Nested->Chooser, Loops, Row)) return Found;
    }
    return nullptr;
}
}

bool UTPSPortAnimationLibrary::SplitGaitTransitionDatabase(UPoseSearchDatabase* Loops,
    UPoseSearchDatabase* Transitions, UChooserTable* Chooser, FString& OutReport)
{
    OutReport.Reset();
    auto Fail = [&OutReport](const TCHAR* Message) { OutReport = Message; return false; };
    if (!Loops || !Transitions || Loops == Transitions || !Chooser)
        return Fail(TEXT("Expected separate loop/transition databases and a Chooser."));
    const bool bRun = Loops->GetName().EndsWith(TEXT("_Stand_Run_Loops"));
    if (!bRun && !Loops->GetName().EndsWith(TEXT("_Stand_Sprint_Loops")))
        return Fail(TEXT("Expected a standing Run or Sprint loop database."));
    if (Transitions->GetName() != Loops->GetName().Replace(TEXT("_Loops"), TEXT("_Transitions")))
        return Fail(TEXT("Transition database must be a named duplicate of the loop database."));
    if (Loops->Schema != Transitions->Schema || Loops->NormalizationSet != Transitions->NormalizationSet
        || Loops->GetNumAnimationAssets() != Transitions->GetNumAnimationAssets())
        return Fail(TEXT("Transition database must be an unmodified duplicate."));
    auto* Normalization = const_cast<UPoseSearchNormalizationSet*>(Loops->NormalizationSet.Get());
    if (!Normalization || !Normalization->Databases.Contains(Loops))
        return Fail(TEXT("Expected the loop database in a shared normalization set."));

    const TArray<FName> Expected = bRun ? TArray<FName>{
        TEXT("M_Neutral_Transition_Walk_to_Run_Lfoot"), TEXT("M_Neutral_Transition_Walk_to_Run_Rfoot"),
        TEXT("M_Neutral_Transition_Sprint_to_Run_Lfoot"), TEXT("M_Neutral_Transition_Sprint_to_Run_Rfoot")
    } : TArray<FName>{
        TEXT("M_Neutral_Transition_Run_to_Sprint_Lfoot"), TEXT("M_Neutral_Transition_Run_to_Sprint_Rfoot"),
        TEXT("M_Neutral_Transition_Walk_to_Sprint_Lfoot"), TEXT("M_Neutral_Transition_Walk_to_Sprint_Rfoot")
    };
    TArray<int32> TransitionIndices;
    TSet<FName> Found;
    for (int32 Index = 0; Index < Loops->GetNumAnimationAssets(); ++Index)
    {
        const FPoseSearchDatabaseAnimationAsset* Entry = Loops->GetDatabaseAnimationAsset(Index);
        const FPoseSearchDatabaseAnimationAsset* Copy = Transitions->GetDatabaseAnimationAsset(Index);
        if (!Entry || !Copy || !(*Entry == *Copy))
            return Fail(TEXT("Duplicate entries differ from the loop database."));
        if (UObject* Asset = Entry->GetAnimationAsset(); Asset && Expected.Contains(Asset->GetFName()))
        { TransitionIndices.Add(Index); Found.Add(Asset->GetFName()); }
    }
    if (TransitionIndices.IsEmpty() || TransitionIndices.Num() != Found.Num()
        || TransitionIndices.Num() == Loops->GetNumAnimationAssets())
        return Fail(TEXT("Expected distinct gait-change clips and at least one remaining loop."));

    int32 LoopRow = INDEX_NONE;
    UChooserTable* Table = FindLoopTable(Chooser, Loops, LoopRow);
    if (!Table || Table->ColumnsStructs.IsEmpty() || Table->IsRowDisabled(LoopRow))
        return Fail(TEXT("Cannot find an enabled loop row in the Chooser."));
    const FName Gate = GET_FUNCTION_NAME_CHECKED(UTPSAnimInstance, TPSShouldSearchGaitTransitions);
    const FBoolContextProperty* ExistingBinding = nullptr;
    for (const FInstancedStruct& Data : Table->ColumnsStructs)
    {
        const auto* Column = Data.GetPtr<FBoolColumn>();
        if (!Column || Column->RowValuesWithAny.Num() != Table->ResultsStructs.Num())
            return Fail(TEXT("Expected fully populated bool filters in the gait Chooser."));
        if (const auto* Binding = Column->InputValue.GetPtr<FBoolContextProperty>())
        {
            if (Binding->Binding.PropertyBindingChain.Contains(Gate))
                return Fail(TEXT("Gait transition filter already exists; refusing duplicate setup."));
            if (!ExistingBinding) ExistingBinding = Binding;
        }
    }
    if (!ExistingBinding) return Fail(TEXT("No context binding to copy for the gait filter."));
    // Copy before adding a column can reallocate the array containing this binding.
    FBoolContextProperty Binding = *ExistingBinding;
    Binding.Binding.PropertyBindingChain = { Gate };
    Binding.Binding.CompiledBinding.Reset();

    const FScopedTransaction Transaction(NSLOCTEXT("TPSPort", "SplitGaitTransitions", "Separate gait transitions from locomotion loops"));
    Loops->Modify();
    Transitions->Modify();
    Normalization->Modify();
    Chooser->Modify();
    Table->Modify();
    for (int32 Index = Transitions->GetNumAnimationAssets() - 1; Index >= 0; --Index)
        if (!TransitionIndices.Contains(Index)) Transitions->RemoveAnimationAssetAt(Index);
    for (int32 Index = TransitionIndices.Num() - 1; Index >= 0; --Index)
        Loops->RemoveAnimationAssetAt(TransitionIndices[Index]);
    Transitions->Tags.Remove(TEXT("Loops"));
    Transitions->Tags.AddUnique(TEXT("Transitions"));
    Normalization->Databases.AddUnique(Transitions);

    const int32 NewRow = Table->ResultsStructs.Num();
    FInstancedStruct Result = Table->ResultsStructs[LoopRow];
    Result.GetMutable<FAssetChooser>().Asset = Transitions;
    Table->ResultsStructs.Add(MoveTemp(Result));
    Table->DisabledRows.SetNum(NewRow + 1);
    Table->DisabledRows[NewRow] = false;
    for (FInstancedStruct& Data : Table->ColumnsStructs)
    {
        FChooserColumnBase& Column = Data.GetMutable<FChooserColumnBase>();
        Column.SetNumRows(NewRow + 1);
        Column.CopyRow(Column, LoopRow, NewRow);
    }
    FInstancedStruct GateData;
    GateData.InitializeAs<FBoolColumn>();
    FBoolColumn& GateColumn = GateData.GetMutable<FBoolColumn>();
    GateColumn.InputValue.InitializeAs<FBoolContextProperty>(Binding);
    GateColumn.RowValuesWithAny.Init(EBoolColumnCellValue::MatchAny, NewRow + 1);
    GateColumn.RowValuesWithAny[NewRow] = EBoolColumnCellValue::MatchTrue;
    Table->ColumnsStructs.Add(MoveTemp(GateData));
    Table->Compile(true);
    Table->PopulateCookedData(false);
    Chooser->Compile(true);
    Normalization->PostEditChange();
    Loops->PostEditChange();
    Transitions->PostEditChange();
    for (UObject* Asset : TArray<UObject*>{ Loops, Transitions, Normalization, Chooser }) Asset->MarkPackageDirty();

    auto Report = MakeShared<FJsonObject>();
    Report->SetStringField(TEXT("loops"), Loops->GetPathName());
    Report->SetStringField(TEXT("transitions"), Transitions->GetPathName());
    Report->SetStringField(TEXT("chooser"), Chooser->GetPathName());
    Report->SetStringField(TEXT("table"), Table->GetName());
    Report->SetStringField(TEXT("normalization"), Normalization->GetPathName());
    Report->SetNumberField(TEXT("loop_entries"), Loops->GetNumAnimationAssets());
    Report->SetNumberField(TEXT("transition_entries"), Transitions->GetNumAnimationAssets());
    Report->SetNumberField(TEXT("transition_row"), NewRow);
    Report->SetStringField(TEXT("gate"), Gate.ToString());
    FJsonSerializer::Serialize(Report, TJsonWriterFactory<>::Create(&OutReport));
    return true;
}
