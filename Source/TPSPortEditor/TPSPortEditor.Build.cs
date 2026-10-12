using UnrealBuildTool;

public class TPSPortEditor : ModuleRules
{
    public TPSPortEditor(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        PublicDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine" });
        PrivateDependencyModuleNames.AddRange(new[]
        {
            "PADO", "UnrealEd", "BlueprintGraph", "Kismet", "KismetCompiler",
            "AnimGraph", "AnimGraphRuntime", "Json", "Chooser", "PoseSearch", "EnhancedInput", "GameplayAbilities", "GameplayTags"
        });
    }
}
