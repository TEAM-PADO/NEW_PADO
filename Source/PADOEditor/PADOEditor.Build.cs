using UnrealBuildTool;

/** @brief 레벨 검사 의존성을 게임 실행 파일과 분리하는 에디터 전용 모듈입니다. */
public class PADOEditor : ModuleRules
{
	public PADOEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PrivateIncludePaths.Add(ModuleDirectory);
		PublicDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine", "DataValidation" });
		PrivateDependencyModuleNames.AddRange(new[] { "PADO", "UnrealEd", "EngineSettings", "MessageLog", "AssetRegistry", "StateTreeModule", "UMG", "UMGEditor", "Slate", "SlateCore", "ToolMenus", "InputCore", "CommonInput", "RenderCore", "RHI", "ImageCore", "PythonScriptPlugin" });

		// Tutorial: 부서지는 오브젝트 조각 도구(UPDFractureToolLibrary)
		PrivateDependencyModuleNames.AddRange(new[] { "GeometryCollectionEngine", "FractureEngine", "PlanarCut", "DataflowCore", "DataflowEngine", "Chaos" });
	}
}
