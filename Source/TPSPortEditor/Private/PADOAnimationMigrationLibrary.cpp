#include "PADOAnimationMigrationLibrary.h"

#include "AssetHeaderPatcher.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Dom/JsonObject.h"
#include "HAL/FileManager.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "UObject/Package.h"
#include "UObject/UObjectHash.h"
#include "UObject/UnrealType.h"

namespace PADOAnimationMigration
{
FString AbsoluteDirectory(const FString& Path)
{
    FString Result = FPaths::ConvertRelativePathToFull(Path);
    FPaths::NormalizeDirectoryName(Result);
    FPaths::CollapseRelativeDirectories(Result);
    return Result;
}

FString Json(const TSharedRef<FJsonObject>& Object)
{
    FString Result;
    FJsonSerializer::Serialize(Object, TJsonWriterFactory<>::Create(&Result));
    return Result;
}

TSharedRef<FJsonObject> DescribeObject(UObject* Object, const TArray<FName>& Names)
{
    auto Result = MakeShared<FJsonObject>();
    Result->SetStringField(TEXT("path"), Object->GetPathName());
    Result->SetStringField(TEXT("class"), Object->GetClass()->GetPathName());
    TArray<TSharedPtr<FJsonValue>> Properties;
    TSet<FName> Found;
    for (TFieldIterator<FProperty> It(Object->GetClass()); It; ++It)
    {
        const FProperty* Property = *It;
        if (!Names.IsEmpty() && !Names.Contains(Property->GetFName())) continue;
        if (Names.IsEmpty() && Property->HasAnyPropertyFlags(CPF_Transient | CPF_DuplicateTransient | CPF_SkipSerialization)) continue;
        Found.Add(Property->GetFName());
        auto Item = MakeShared<FJsonObject>();
        Item->SetStringField(TEXT("name"), Property->GetName());
        Item->SetStringField(TEXT("type"), Property->GetCPPType());
        FString Value;
        Property->ExportText_InContainer(0, Value, Object, nullptr, Object, PPF_None);
        Item->SetStringField(TEXT("value"), Value);
        Properties.Add(MakeShared<FJsonValueObject>(Item));
    }
    TArray<TSharedPtr<FJsonValue>> Missing;
    for (FName Name : Names)
        if (!Found.Contains(Name)) Missing.Add(MakeShared<FJsonValueString>(Name.ToString()));
    Result->SetArrayField(TEXT("properties"), Properties);
    Result->SetArrayField(TEXT("missing_properties"), Missing);
    return Result;
}
}

FString UPADOAnimationMigrationLibrary::CopyMissingAnimationPackages(const FString& SourceProjectDirectory,
    const TMap<FString, FString>& PackageRemapping, const TArray<FString>& SourcePackagesToWrite)
{
    using namespace PADOAnimationMigration;
    auto Receipt = MakeShared<FJsonObject>();
    Receipt->SetBoolField(TEXT("success"), false);
    Receipt->SetBoolField(TEXT("preflight_passed"), false);
    Receipt->SetNumberField(TEXT("mapping_count"), PackageRemapping.Num());
    Receipt->SetNumberField(TEXT("requested_count"), SourcePackagesToWrite.Num());
    Receipt->SetNumberField(TEXT("written_count"), 0);
    Receipt->SetStringField(TEXT("method"), TEXT("UE AssetTools FAssetHeaderPatcher"));
    auto Fail = [&](const FString& Message)
    {
        Receipt->SetStringField(TEXT("error"), Message);
        return Json(Receipt);
    };
    if (!IsInGameThread()) return Fail(TEXT("Must be called from the editor game thread."));
    if (SourceProjectDirectory.IsEmpty() || FPaths::IsRelative(SourceProjectDirectory))
        return Fail(TEXT("Source project must be an absolute directory."));
    const FString SourceProject = AbsoluteDirectory(SourceProjectDirectory);
    const FString TargetProject = AbsoluteDirectory(FPaths::ProjectDir());
    Receipt->SetStringField(TEXT("source_project"), SourceProject);
    Receipt->SetStringField(TEXT("target_project"), TargetProject);
    const bool bOriginalCMCBackup = SourceProject.Equals(
        TEXT("D:/Unreal/Projects/GameAnimationSample/Saved/TPSPort/Backup"), ESearchCase::IgnoreCase);
    if ((!SourceProject.Equals(TEXT("D:/Unreal/Projects/GameAnimationSample"), ESearchCase::IgnoreCase)
        && !bOriginalCMCBackup) || !TargetProject.Equals(TEXT("D:/Unreal/Projects/NEW_PADO"), ESearchCase::IgnoreCase))
        return Fail(TEXT("This operation is restricted to the reviewed GASP source or original CMC backup -> NEW_PADO."));
    if (bOriginalCMCBackup && (SourcePackagesToWrite.Num() != 1
        || SourcePackagesToWrite[0] != TEXT("/Game/Blueprints/SandboxCharacter_CMC_ABP")))
        return Fail(TEXT("The original backup may only supply SandboxCharacter_CMC_ABP."));
    if (PackageRemapping.IsEmpty() || SourcePackagesToWrite.IsEmpty())
        return Fail(TEXT("A complete reference map and a nonempty write subset are required."));

    const FString SourceContent = SourceProject / TEXT("Content");
    const FString TargetContent = TargetProject / TEXT("Content");
    const FString TargetGASP = TargetContent / TEXT("PADO/GASP");
    IFileManager& Files = IFileManager::Get();
    IAssetRegistry& Registry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
    TMap<FString, FString> FileRemapping;
    TMap<FString, FString> SourceFiles;
    TMap<FString, FString> DestinationFiles;
    for (const TPair<FString, FString>& Pair : PackageRemapping)
    {
        FText Reason;
        if (!Pair.Key.StartsWith(TEXT("/Game/"), ESearchCase::CaseSensitive)
            || !FPackageName::IsValidLongPackageName(Pair.Key, false, &Reason))
            return Fail(TEXT("Invalid source package: ") + Pair.Key);
        if (!Pair.Value.StartsWith(TEXT("/Game/PADO/GASP/"), ESearchCase::CaseSensitive)
            || !FPackageName::IsValidLongPackageName(Pair.Value, false, &Reason))
            return Fail(TEXT("Destination must be a package below /Game/PADO/GASP/: ") + Pair.Value);
        if (FPackageName::GetShortName(Pair.Key) != FPackageName::GetShortName(Pair.Value))
            return Fail(TEXT("The migration preserves asset names; reviewed object renames need separate authoring: ") + Pair.Key);
        const FString SourceFile = AbsoluteDirectory(SourceContent / (Pair.Key.RightChop(6) + TEXT(".uasset")));
        const FString DestinationFile = AbsoluteDirectory(TargetContent / (Pair.Value.RightChop(6) + TEXT(".uasset")));
        if (!FPaths::IsUnderDirectory(SourceFile, SourceContent) || !FPaths::IsUnderDirectory(DestinationFile, TargetGASP))
            return Fail(TEXT("Resolved file path escaped its reviewed content root: ") + Pair.Key);
        FileRemapping.Add(SourceFile, DestinationFile);
        SourceFiles.Add(Pair.Key, SourceFile);
        DestinationFiles.Add(Pair.Key, DestinationFile);
    }

    TArray<FString> FilesToPatch;
    TSet<FString> UniqueWrites;
    TSet<FString> UniqueWriteDestinations;
    TArray<TSharedPtr<FJsonValue>> FileReceipts;
    TMap<FString, TSharedPtr<FJsonObject>> FileReceiptBySource;
    for (const FString& Package : SourcePackagesToWrite)
    {
        const FString* SourceFile = SourceFiles.Find(Package);
        const FString* DestinationFile = DestinationFiles.Find(Package);
        const FString* DestinationPackage = PackageRemapping.Find(Package);
        if (!SourceFile || !DestinationFile || !DestinationPackage)
            return Fail(TEXT("Write package is outside the complete reference map: ") + Package);
        if (UniqueWrites.Contains(Package.ToLower())) return Fail(TEXT("Duplicate write request: ") + Package);
        UniqueWrites.Add(Package.ToLower());
        // Reference-only aliases may converge, but writing two packages to one file is never allowed.
        if (UniqueWriteDestinations.Contains(DestinationFile->ToLower()))
            return Fail(TEXT("Multiple write requests target the same package: ") + *DestinationPackage);
        UniqueWriteDestinations.Add(DestinationFile->ToLower());
        if (Files.FileSize(**SourceFile) <= 0) return Fail(TEXT("Source .uasset is absent or empty: ") + *SourceFile);
        for (const TCHAR* Extension : { TEXT(".umap"), TEXT(".uexp"), TEXT(".ubulk"), TEXT(".uptnl"), TEXT(".m.ubulk"), TEXT(".upayload") })
        {
            const FString Sidecar = SourceFile->LeftChop(7) + Extension;
            if (Files.FileExists(*Sidecar)) return Fail(TEXT("Split/world packages require a separate migration path: ") + Sidecar);
        }
        if (Files.FileExists(**DestinationFile) || Files.DirectoryExists(**DestinationFile)
            || Files.FileExists(*(DestinationFile->LeftChop(7) + TEXT(".umap")))
            || FindPackage(nullptr, **DestinationPackage))
            return Fail(TEXT("Refusing to overwrite an existing file or loaded package: ") + *DestinationPackage);
        TArray<FAssetData> ExistingAssets;
        Registry.GetAssetsByPackageName(FName(**DestinationPackage), ExistingAssets, true);
        if (!ExistingAssets.IsEmpty()) return Fail(TEXT("Destination already exists in the asset registry: ") + *DestinationPackage);
        for (const TCHAR* Extension : { TEXT(".uexp"), TEXT(".ubulk"), TEXT(".uptnl"), TEXT(".m.ubulk"), TEXT(".upayload") })
            if (Files.FileExists(*(DestinationFile->LeftChop(7) + Extension)))
                return Fail(TEXT("Destination has an existing package sidecar: ") + *DestinationFile);

        FilesToPatch.Add(*SourceFile);
        auto Item = MakeShared<FJsonObject>();
        Item->SetStringField(TEXT("source_package"), Package);
        Item->SetStringField(TEXT("destination_package"), *DestinationPackage);
        Item->SetStringField(TEXT("source_file"), *SourceFile);
        Item->SetStringField(TEXT("destination_file"), *DestinationFile);
        FileReceipts.Add(MakeShared<FJsonValueObject>(Item));
        FileReceiptBySource.Add(*SourceFile, Item);
    }

    // File-based construction never consults the target's /Game mount for source files.
    // All known references are remapped, while only the explicit missing subset is written.
    const TMap<FString, FString> NoGlobalMountReplacements;
    FAssetHeaderPatcher::FContext Context(TEXT("Game"), TEXT("Game"), SourceProject, TargetProject,
        FileRemapping, NoGlobalMountReplacements, &FilesToPatch);
    const TMap<FString, FString>& GeneratedMap = Context.GetLongPackagePathRemapping();
    for (const TPair<FString, FString>& Pair : PackageRemapping)
    {
        const FString* GeneratedDestination = GeneratedMap.Find(Pair.Key);
        if (!GeneratedDestination || *GeneratedDestination != Pair.Value)
            return Fail(TEXT("Engine patcher inferred a different package mapping; no files written: ") + Pair.Key);
    }
    Receipt->SetBoolField(TEXT("preflight_passed"), true);
    Receipt->SetArrayField(TEXT("files"), FileReceipts);

    // Recheck every destination immediately before invoking the writer. This operation runs
    // synchronously on the editor thread, so no asset authoring tick can intervene.
    for (const FString& SourceFile : FilesToPatch)
        if (Files.FileExists(*FileRemapping.FindChecked(SourceFile)))
            return Fail(TEXT("Destination appeared after preflight: ") + FileRemapping.FindChecked(SourceFile));
    FAssetHeaderPatcher Patcher(Context);
    Patcher.PatchAsync().Wait();
    const TMap<FString, FString> Patched = Patcher.GetPatchedFiles();
    const TMap<FString, FAssetHeaderPatcher::EResult> Errors = Patcher.GetErrorFiles();
    TArray<FString> ScanFiles;
    for (const FString& SourceFile : FilesToPatch)
    {
        const FString& DestinationFile = FileRemapping.FindChecked(SourceFile);
        TSharedPtr<FJsonObject> Item = FileReceiptBySource.FindChecked(SourceFile);
        const FAssetHeaderPatcher::EResult* Error = Errors.Find(SourceFile);
        const bool bPatched = Patched.Contains(SourceFile);
        const bool bExists = Files.FileExists(*DestinationFile);
        Item->SetStringField(TEXT("status"), Error ? LexToString(*Error) : bPatched ? TEXT("Success") : TEXT("NotPatched"));
        Item->SetBoolField(TEXT("destination_exists"), bExists);
        Item->SetNumberField(TEXT("destination_bytes"), bExists ? double(Files.FileSize(*DestinationFile)) : 0.0);
        if (bPatched && bExists) ScanFiles.Add(DestinationFile);
    }
    if (!ScanFiles.IsEmpty()) Registry.ScanFilesSynchronous(ScanFiles, true);
    Receipt->SetNumberField(TEXT("written_count"), ScanFiles.Num());
    Receipt->SetNumberField(TEXT("error_count"), Errors.Num());
    Receipt->SetStringField(TEXT("patcher_status"), LexToString(Patcher.GetPatchResult()));
    Receipt->SetBoolField(TEXT("success"), Errors.IsEmpty() && ScanFiles.Num() == FilesToPatch.Num()
        && Patcher.GetPatchResult() == FAssetHeaderPatcher::EResult::Success);
    Receipt->SetStringField(TEXT("limitation"), TEXT("Header patching requires a subsequent asset load/reference validation. Failed files are reported and never silently retried or overwritten."));
    return Json(Receipt);
}

FString UPADOAnimationMigrationLibrary::ExportAuthoredProperties(UObject* Object,
    const TArray<FName>& PropertyNames, bool bIncludeOwnedObjects)
{
    using namespace PADOAnimationMigration;
    auto Result = MakeShared<FJsonObject>();
    if (!IsInGameThread() || !IsValid(Object))
    {
        Result->SetBoolField(TEXT("success"), false);
        Result->SetStringField(TEXT("error"), TEXT("Expected a valid object on the editor game thread."));
        return Json(Result);
    }
    Result->SetBoolField(TEXT("success"), true);
    Result->SetObjectField(TEXT("object"), DescribeObject(Object, PropertyNames));
    TArray<TSharedPtr<FJsonValue>> Owned;
    if (bIncludeOwnedObjects)
    {
        TArray<UObject*> Children;
        GetObjectsWithOuter(Object, Children, EGetObjectsFlags::IncludeNestedObjects);
        Children.Sort([](const UObject& A, const UObject& B) { return A.GetPathName() < B.GetPathName(); });
        for (UObject* Child : Children)
            if (IsValid(Child)) Owned.Add(MakeShared<FJsonValueObject>(DescribeObject(Child, PropertyNames)));
    }
    Result->SetArrayField(TEXT("owned_objects"), Owned);
    return Json(Result);
}
