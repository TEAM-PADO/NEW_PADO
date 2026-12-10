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
			"AnimGraphRuntime", "PoseSearch", "AnimationWarpingRuntime", "BlendStack", "Chooser", "MotionWarping",
			
			// GMS
			"GameplayTags", "GameplayMessageRuntime",

			// Online Sessions
			"OnlineSubsystem", "OnlineSubsystemUtils", "CoreOnline",

			// AI
			"AIModule", "GameplayAbilities", "GameplayTags", "GameplayTasks", "StateTreeModule", "GameplayStateTreeModule",

			// Player / Item: 발 기록의 표면 재질, 트레이서 Cue
			"PhysicsCore", "Niagara",

			// Environment: planter PCG placement and grass generation
			"PCG",
		});


		PrivateDependencyModuleNames.AddRange(new string[] { "NavigationSystem", "Json", "LevelSequence", "MovieScene", "MovieSceneTracks", "ImageCore", "MediaAssets", "MediaUtils", "Media", "AudioMixer" });

		// Tutorial: 부서지는 오브젝트(APDBreakableActor)의 지오메트리 컬렉션 조각
		PrivateDependencyModuleNames.Add("GeometryCollectionEngine");

		/** 기존 OSS가 초기화한 Steam SDK로 호스트 로비 유형만 변경합니다. */
		bool bSteamLobbyVisibility = Target.Platform == UnrealTargetPlatform.Win64
			|| Target.Platform == UnrealTargetPlatform.Linux || Target.Platform == UnrealTargetPlatform.Mac;
		PrivateDefinitions.Add("WITH_PD_STEAM_LOBBY_VISIBILITY=" + (bSteamLobbyVisibility ? "1" : "0"));
		PrivateDefinitions.Add("WITH_PD_STEAM_PORTRAITS=" + (bSteamLobbyVisibility ? "1" : "0"));
		if (bSteamLobbyVisibility)
		{
			PrivateDependencyModuleNames.Add("SteamShared");
			AddEngineThirdPartyPrivateStaticDependencies(Target, "Steamworks");
		}

		// UI: Common UI + MVVM (UMG Viewmodel)
		PublicDependencyModuleNames.AddRange(new string[] { "UMG", "CommonUI", "CommonInput", "ModelViewViewModel", "FieldNotification", "DeveloperSettings" });
		PrivateDependencyModuleNames.AddRange(new string[] { "Slate", "SlateCore", "Renderer", "RenderCore", "RHI" });
		
		if (Target.bBuildEditor)
		{
			PrivateDependencyModuleNames.AddRange(new string[]
			{
				"MeshDescription",
				"StaticMeshDescription",
				/** @brief 에디터 쿠킹 사전 검사에서 기본 Packaging 설정만 조회합니다. */
				"DeveloperToolSettings"
			});
		}
	}
}
