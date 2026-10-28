using UnrealBuildTool;
using System.IO;

public class TPSPortEditor : ModuleRules
{
    public TPSPortEditor(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        // Reviewed UE 5.8 AssetHeaderPatcher bridge; its internal structs use engine-only attribute placement.
        bValidateInternalApi = false;
        PrivateIncludePaths.Add(Path.Combine(EngineDirectory, "Source/Developer/AssetTools/Internal"));
        PrivateIncludePaths.Add(Path.Combine(EngineDirectory, "Source/Runtime/CoreUObject/Internal"));
        PublicDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine" });
        PrivateDependencyModuleNames.AddRange(new[]
        {
            "PADO", "UnrealEd", "BlueprintGraph", "Kismet", "KismetCompiler",
            "AnimGraph", "AnimGraphRuntime", "Json", "AssetTools", "AssetRegistry", "Chooser", "PoseSearch", "BlendStack", "EnhancedInput", "GameplayAbilities", "GameplayTags",
            "DataflowCore", "DataflowEngine", "ChaosClothAssetEngine", "ChaosOutfitAssetEngine", "MetaHumanCharacter", "MetaHumanCharacterEditor"
        });
    }
}
