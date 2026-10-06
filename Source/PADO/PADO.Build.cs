// Copyright Epic Games, Inc. All Rights Reserved.

using UnrealBuildTool;

public class PADO : ModuleRules
{
	public PADO(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		// 도메인 폴더(Source/PADO/<Domain>/)의 헤더를 "UI/PDUISubsystem.h"처럼 include할 수 있게 모듈 루트를 include 경로에 추가
		PublicIncludePaths.Add(ModuleDirectory);
	
		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core", "CoreUObject", "Engine", "InputCore", "EnhancedInput",
			
			// GASP
			"AnimGraphRuntime", "PoseSearch", "AnimationWarpingRuntime", "BlendStack", "Chooser",
			
			// GMS
			"GameplayTags", "GameplayMessageRuntime",

			// AI
			"AIModule", "GameplayAbilities", "GameplayTags", "GameplayTasks", "StateTreeModule", "GameplayStateTreeModule",

			// Player / Item: 발 기록의 표면 재질, 트레이서 Cue
			"PhysicsCore", "Niagara",
		});


		PrivateDependencyModuleNames.AddRange(new string[] {  });

		// UI: Common UI + MVVM (UMG Viewmodel)
		PublicDependencyModuleNames.AddRange(new string[] { "UMG", "CommonUI", "CommonInput", "ModelViewViewModel", "FieldNotification", "DeveloperSettings" });
		PrivateDependencyModuleNames.AddRange(new string[] { "Slate", "SlateCore" });
		
		// Uncomment if you are using online features
		// PrivateDependencyModuleNames.Add("OnlineSubsystem");

		// To include OnlineSubsystemSteam, add it to the plugins section in your uproject file with the Enabled attribute set to true
	}
}
