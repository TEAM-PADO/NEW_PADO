#include "PDLevelValidator.h"

#include "Character/PDPlayerController.h"
#include "Character/PDPlayerState.h"
#include "Components/BoxComponent.h"
#include "Core/GameFlow/PDGameFlowSettings.h"
#include "Core/Raid/PDRaidExtractionPoint.h"
#include "Core/Raid/PDRaidGameMode.h"
#include "Core/Raid/PDRaidGameState.h"
#include "Core/Station/PDStationGameMode.h"
#include "Core/Station/PDStationGameState.h"
#include "Engine/Level.h"
#include "Engine/LevelStreaming.h"
#include "Engine/World.h"
#include "Engine/WorldComposition.h"
#include "GameMapsSettings.h"
#include "GameFramework/PlayerStart.h"
#include "GameFramework/WorldSettings.h"
#include "Misc/DataValidation.h"
#include "Misc/PackageName.h"
#include "Misc/UObjectToken.h"

namespace PDLevelValidation
{
	enum class ERole { None, Menu, Station, Raid };

	/** @brief 맵 에셋 이름 대신 기존 지역 설정의 패키지 참조로 역할을 결정합니다. */
	ERole GetRole(const UWorld& World, const UPDGameFlowSettings& Settings)
	{
		const FString Package = World.GetOutermost()->GetName();
		if (Package == Settings.MainMenuMap.ToSoftObjectPath().GetLongPackageName()) { return ERole::Menu; }
		if (Package == Settings.StationMap.ToSoftObjectPath().GetLongPackageName()) { return ERole::Station; }
		for (const FPDRegionDefinition& Region : Settings.Regions)
		{
			if (Region.bIsAvailable && Package == Region.Level.ToSoftObjectPath().GetLongPackageName()) { return ERole::Raid; }
		}
		return ERole::None;
	}

	/** @brief Data Validation과 Map Check 양쪽에서 같은 진단·클릭 가능한 원본을 사용합니다. */
	void Issue(FDataValidationContext& Context, const UObject* Source, const TCHAR* Code, const FString& Text,
		EMessageSeverity::Type Severity = EMessageSeverity::Error)
	{
		Context.AddMessage(Severity, FText::FromString(FString::Printf(TEXT("[%s] %s"), Code, *Text)))
			->AddToken(FUObjectToken::Create(Source));
	}

	/** @brief URL 임시 오버라이드를 제외하고 엔진의 월드 지정→맵 접두사→프로젝트 기본 순서를 따릅니다. */
	UClass* ResolveGameMode(const UWorld& World, const AWorldSettings& WorldSettings)
	{
		if (WorldSettings.DefaultGameMode) { return WorldSettings.DefaultGameMode.Get(); }
		const FString PrefixClass = UGameMapsSettings::GetGameModeForMapName(FPackageName::GetShortName(World.GetOutermost()));
		if (!PrefixClass.IsEmpty())
		{
			if (UClass* Class = LoadClass<AGameModeBase>(nullptr, *PrefixClass)) { return Class; }
		}
		return LoadClass<AGameModeBase>(nullptr, *UGameMapsSettings::GetGlobalDefaultGameMode());
	}
}

bool UPDLevelValidator::IsConfiguredWorld(const UWorld& World, const UPDGameFlowSettings& Settings)
{
	return !World.IsGameWorld() && World.WorldType != EWorldType::EditorPreview
		&& PDLevelValidation::GetRole(World, Settings) != PDLevelValidation::ERole::None;
}

EDataValidationResult UPDLevelValidator::ValidateConfiguredWorld(const UWorld& World, const UPDGameFlowSettings& Settings,
	FDataValidationContext& Context)
{
	if (!IsConfiguredWorld(World, Settings)) { return EDataValidationResult::NotValidated; }
	const EDataValidationResult Configuration = Settings.IsDataValid(Context);
	const EDataValidationResult Layout = ValidateWorldLayout(World, Settings, Context);
	return Configuration == EDataValidationResult::Invalid || Layout == EDataValidationResult::Invalid
		? EDataValidationResult::Invalid : EDataValidationResult::Valid;
}

EDataValidationResult UPDLevelValidator::ValidateWorldLayout(const UWorld& World, const UPDGameFlowSettings& Settings,
	FDataValidationContext& Context)
{
	using namespace PDLevelValidation;
	if (!IsConfiguredWorld(World, Settings)) { return EDataValidationResult::NotValidated; }
	const uint32 Before = Context.GetNumErrors();
	const ERole Role = GetRole(World, Settings);
	const AWorldSettings* WorldSettings = World.PersistentLevel ? World.GetWorldSettings(false, false) : nullptr;
	if (!WorldSettings)
	{
		Issue(Context, &World, TEXT("PD.Level.WorldSettings"), TEXT("맵의 PersistentLevel 또는 WorldSettings가 없습니다."));
		return EDataValidationResult::Invalid;
	}
	UClass* ModeClass = ResolveGameMode(World, *WorldSettings);
	UClass* ExpectedMode = Role == ERole::Station ? APDStationGameMode::StaticClass() : APDRaidGameMode::StaticClass();
	if (Role != ERole::Menu && (!ModeClass || !ModeClass->IsChildOf(ExpectedMode)))
	{
		Issue(Context, WorldSettings, TEXT("PD.Level.GameMode"), FString::Printf(TEXT("%s: %s 계열 GameMode가 필요합니다. 현재: %s"),
			*World.GetPathName(), *ExpectedMode->GetName(), *GetNameSafe(ModeClass)));
	}
	else if (Role != ERole::Menu)
	{
		const AGameModeBase* Mode = ModeClass->GetDefaultObject<AGameModeBase>();
		UClass* ExpectedState = Role == ERole::Station ? APDStationGameState::StaticClass() : APDRaidGameState::StaticClass();
		if (!Mode->GameStateClass || !Mode->GameStateClass->IsChildOf(ExpectedState)
			|| !Mode->PlayerControllerClass || !Mode->PlayerControllerClass->IsChildOf(APDPlayerController::StaticClass())
			|| !Mode->PlayerStateClass || !Mode->PlayerStateClass->IsChildOf(APDPlayerState::StaticClass()) || !Mode->DefaultPawnClass)
		{
			Issue(Context, WorldSettings, TEXT("PD.Level.GameModeReferences"),
				TEXT("GameMode의 GameState·PlayerController·PlayerState 계열과 DefaultPawn 참조를 확인해 주세요: ") + ModeClass->GetPathName());
		}
	}
	if (Role == ERole::Menu)
	{
		return Context.GetNumErrors() > Before ? EDataValidationResult::Invalid : EDataValidationResult::Valid;
	}

	bool bPartial = World.IsPartitionedWorld() || World.WorldComposition != nullptr;
	for (const ULevelStreaming* Streaming : World.GetStreamingLevels())
	{
		bPartial |= Streaming && !Streaming->IsLevelLoaded();
	}
	if (bPartial)
	{
		Issue(Context, &World, TEXT("PD.Level.PartialWorld"),
			TEXT("로드된 레벨·액터만 검사했습니다. 스트리밍·World Partition 전체의 시작점·탈출구 누락과 ID 중복은 별도 확인이 필요합니다."), EMessageSeverity::Warning);
	}
	int32 Starts = 0, Exits = 0;
	TSet<FName> ExitIds;
	for (const ULevel* Level : World.GetLevels())
	{
		if (!Level) { continue; }
		for (const AActor* Actor : Level->Actors)
		{
			if (!IsValid(Actor) || Actor->IsEditorOnly()) { continue; }
			if (Actor->IsA<APlayerStart>()) { ++Starts; }
			const APDRaidExtractionPoint* Exit = Cast<APDRaidExtractionPoint>(Actor);
			if (!Exit || Role != ERole::Raid) { continue; }
			++Exits;
			if (Exit->ExitId.IsNone() || ExitIds.Contains(Exit->ExitId))
			{
				Issue(Context, Exit, TEXT("PD.Level.ExitId"), TEXT("탈출구 ExitId가 비어 있거나 로드된 다른 탈출구와 중복됩니다: ") + Exit->ExitId.ToString());
			}
			ExitIds.Add(Exit->ExitId);
			if (!FMath::IsFinite(Exit->ExtractionDuration) || Exit->ExtractionDuration <= 0.f)
			{
				Issue(Context, Exit, TEXT("PD.Level.ExitDuration"), TEXT("탈출 체류 시간은 유한한 양수여야 합니다."));
			}
			const UBoxComponent* Box = Exit->ExtractionBox;
			if (!Box || !Exit->GetActorEnableCollision() || !Box->GetGenerateOverlapEvents()
				|| !CollisionEnabledHasQuery(Box->GetCollisionEnabled()) || Box->GetCollisionResponseToChannel(ECC_Pawn) != ECR_Overlap
				|| Box->GetScaledBoxExtent().ContainsNaN() || Box->GetScaledBoxExtent().GetMin() <= UE_SMALL_NUMBER)
			{
				Issue(Context, Exit, TEXT("PD.Level.ExitTrigger"), TEXT("탈출구 Box의 충돌·Query·Overlap Events·Pawn Overlap·유효 크기를 확인해 주세요."));
			}
		}
	}
	if (Starts == 0)
	{
		Issue(Context, WorldSettings, TEXT("PD.Level.PlayerStart"), TEXT("로드된 레벨에 플레이어 시작 위치가 없습니다."), bPartial ? EMessageSeverity::Warning : EMessageSeverity::Error);
	}
	if (Role == ERole::Raid && Exits == 0)
	{
		Issue(Context, WorldSettings, TEXT("PD.Level.ExtractionMissing"), TEXT("로드된 레벨에 PDRaidExtractionPoint 계열 탈출구가 없습니다."), bPartial ? EMessageSeverity::Warning : EMessageSeverity::Error);
	}
	return Context.GetNumErrors() > Before ? EDataValidationResult::Invalid : EDataValidationResult::Valid;
}

bool UPDLevelValidator::CanValidateAsset_Implementation(const FAssetData& AssetData, UObject* Object, FDataValidationContext& Context) const
{
	const UWorld* World = Cast<UWorld>(Object);
	return World && IsConfiguredWorld(*World, *GetDefault<UPDGameFlowSettings>());
}

EDataValidationResult UPDLevelValidator::ValidateLoadedAsset_Implementation(const FAssetData& AssetData, UObject* Asset,
	FDataValidationContext& Context)
{
	const UWorld* World = Cast<UWorld>(Asset);
	if (!World) { return EDataValidationResult::NotValidated; }
	const EDataValidationResult Result = ValidateConfiguredWorld(*World, *GetDefault<UPDGameFlowSettings>(), Context);
	if (Result == EDataValidationResult::Valid) { AssetPasses(Asset); }
	return Result;
}
