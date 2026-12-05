// Copyright PADO. All Rights Reserved.

#include "UI/Loading/PDLoadingScreenSubsystem.h"

#include "Blueprint/UserWidget.h"
#include "Core/GameFlow/Enum/PDGameFlowState.h"
#include "Core/GameFlow/PDGameFlowSettings.h"
#include "Core/GameFlow/PDGameFlowSubsystem.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Engine/PendingNetGame.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/GameStateBase.h"
#include "HAL/IConsoleManager.h"
#include "Misc/PackageName.h"
#include "UI/Loading/PDLoadingScreenWidget.h"
#include "UI/PDUISubsystem.h"
#include "UI/PDUILog.h"
#include "UI/PDUISettings.h"
#include "UObject/UObjectGlobals.h"

namespace PDLoadingScreen
{
	/** 게임 UI 레이아웃(ZOrder 0)과 다른 화면보다 위에 둔다. */
	constexpr int32 ViewportZOrder = 10000;
	constexpr double ResultLayoutTimeoutSeconds = 3.0;
}

bool UPDLoadingScreenSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	return !IsRunningDedicatedServer() && Super::ShouldCreateSubsystem(Outer);
}

void UPDLoadingScreenSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	PreLoadMapHandle = FCoreUObjectDelegates::PreLoadMapWithContext.AddUObject(this, &ThisClass::HandlePreLoadMap);
	PostLoadMapHandle = FCoreUObjectDelegates::PostLoadMapWithWorld.AddUObject(this, &ThisClass::HandlePostLoadMap);
	SeamlessTravelHandle = FWorldDelegates::OnSeamlessTravelStart.AddUObject(this, &ThisClass::HandleSeamlessTravelStart);
}

void UPDLoadingScreenSubsystem::Deinitialize()
{
	FCoreUObjectDelegates::PreLoadMapWithContext.Remove(PreLoadMapHandle);
	FCoreUObjectDelegates::PostLoadMapWithWorld.Remove(PostLoadMapHandle);
	FWorldDelegates::OnSeamlessTravelStart.Remove(SeamlessTravelHandle);
	Hide();
	Screen = nullptr;
	Super::Deinitialize();
}

ETickableTickType UPDLoadingScreenSubsystem::GetTickableTickType() const
{
	return ETickableTickType::Conditional;
}

bool UPDLoadingScreenSubsystem::IsTickable() const
{
	return !HasAnyFlags(RF_ClassDefaultObject) && GetGameInstance() != nullptr;
}

TStatId UPDLoadingScreenSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UPDLoadingScreenSubsystem, STATGROUP_Tickables);
}

UWorld* UPDLoadingScreenSubsystem::GetTickableGameObjectWorld() const
{
	const UGameInstance* Instance = GetGameInstance();
	return Instance ? Instance->GetWorld() : nullptr;
}

void UPDLoadingScreenSubsystem::Tick(float DeltaTime)
{
	if (bPreview)
	{
		return;
	}

	const UPDUISettings* Settings = GetDefault<UPDUISettings>();
	FString MapName;
	if (IsLoading(MapName))
	{
		ReadyAt = 0.0;
		if (!bFirstMapReady && !Settings->bShowLoadingScreenOnStartup)
		{
			return;
		}
		if (!bShowing)
		{
			Show(MapName);
		}
		else if (!MapName.IsEmpty() && MapName != DestinationMap)
		{
			SetDestination(MapName);
		}
		return;
	}
	bFirstMapReady = true;
	if (bShowing)
	{
		// 새 맵이 준비되어도 최소 표시 시간과 추가 유지 시간이 지난 뒤에 내린다.
		const double Now = FPlatformTime::Seconds();
		if (ReadyAt <= 0.0) ReadyAt = Now;
		if (Now - ShownAt >= Settings->MinimumLoadingScreenSeconds && Now - ReadyAt >= Settings->LoadingScreenHoldSeconds)
		{
			if (!PresentUnreadResultAtStation())
			{
				if (Now - ReadyAt < PDLoadingScreen::ResultLayoutTimeoutSeconds) return;
				UE_LOG(LogPDUI, Warning, TEXT("Raid result could not be moved to the station UI."));
			}
			Hide();
		}
	}
	if (!bShowing && RaidResultWorld.Get() != GetTickableGameObjectWorld())
	{
		RaidResult.Reset();
	}
}

bool UPDLoadingScreenSubsystem::RememberRaidResult(UWorld* RaidWorld, bool bExtracted)
{
	if (!RaidWorld || RaidResultWorld.Get() == RaidWorld)
	{
		return false;
	}

	RaidResultWorld = RaidWorld;
	RaidResult = bExtracted;
	// Both outcomes remain unread until the player confirms the result card.
	bRaidResultAcknowledged = false;
	if (bShowing && !bPreview)
	{
		SetDestination(DestinationMap);
	}
	return true;
}

void UPDLoadingScreenSubsystem::AcknowledgeRaidResult(const UWorld* RaidWorld)
{
	if (RaidWorld && RaidResultWorld.Get() == RaidWorld && RaidResult.IsSet())
	{
		bRaidResultAcknowledged = true;
	}
}

bool UPDLoadingScreenSubsystem::IsShowingRaidReturn() const
{
	return bShowing && !bPreview && RaidResult.IsSet()
		&& FCString::Strcmp(DestinationKey(DestinationMap, true), TEXT("Loading.ReturnToStation")) == 0;
}

bool UPDLoadingScreenSubsystem::PresentUnreadResultAtStation()
{
	if (!IsShowingRaidReturn() || bRaidResultAcknowledged)
	{
		return true;
	}

	const UWorld* World = GetTickableGameObjectWorld();
	if (!World || FCString::Strcmp(DestinationKey(World->GetMapName(), true), TEXT("Loading.ReturnToStation")) != 0)
	{
		// A failed return can settle back in the raid world.
		return true;
	}

	ULocalPlayer* Player = GetGameInstance()->GetFirstGamePlayer();
	UPDUISubsystem* UI = Player ? Player->GetSubsystem<UPDUISubsystem>() : nullptr;
	return UI && UI->PresentStationRaidResult(RaidResult.GetValue());
}

void UPDLoadingScreenSubsystem::SetPreview(bool bEnable, const FString& MapName)
{
	bPreview = bEnable;
	if (!bEnable)
	{
		Hide();
		return;
	}
	if (bShowing)
	{
		SetDestination(MapName);
	}
	else
	{
		Show(MapName);
	}
}

const TCHAR* UPDLoadingScreenSubsystem::DestinationKey(const FString& MapName, bool bReturningToStation)
{
	FString ShortName = FPackageName::GetShortName(MapName);
	int32 OptionStart = INDEX_NONE;
	if (ShortName.FindChar(TEXT('?'), OptionStart))
	{
		ShortName.LeftInline(OptionStart);
	}
	ShortName = UWorld::RemovePIEPrefix(ShortName);
	if (ShortName.IsEmpty())
	{
		return TEXT("Loading.Default");
	}

	const auto Matches = [&ShortName](const TSoftObjectPtr<UWorld>& Map)
	{
		return !Map.IsNull() && ShortName.Equals(Map.GetAssetName(), ESearchCase::IgnoreCase);
	};
	const UPDGameFlowSettings* Flow = GetDefault<UPDGameFlowSettings>();
	if (Matches(Flow->StationMap))
	{
		return bReturningToStation ? TEXT("Loading.ReturnToStation") : TEXT("Loading.ToStation");
	}
	if (Flow->Regions.ContainsByPredicate([&Matches](const FPDRegionDefinition& Region){return Matches(Region.Level);}))
	{
		return TEXT("Loading.ToRaid");
	}
	if (Matches(Flow->MainMenuMap))
	{
		return TEXT("Loading.ToMainMenu");
	}
	const FString MainMenuMap = GetDefault<UPDUISettings>()->MainMenuMap.ToString();
	if (!MainMenuMap.IsEmpty() && ShortName.Equals(FPackageName::GetShortName(MainMenuMap), ESearchCase::IgnoreCase))
	{
		return TEXT("Loading.ToMainMenu");
	}
	return TEXT("Loading.Default");
}

FString UPDLoadingScreenSubsystem::StationMapName()
{
	const TSoftObjectPtr<UWorld>& Station = GetDefault<UPDGameFlowSettings>()->StationMap;
	return Station.IsNull() ? FString() : Station.ToSoftObjectPath().GetLongPackageName();
}

FString UPDLoadingScreenSubsystem::DestinationFromTravelURL(const FString& TravelURL)
{
	// 서버 주소로 가는 이동은 방 참가다. 주소에는 맵이 없어 엔진이 기본 맵을 채우므로 정거장으로 본다.
	const FURL URL(nullptr, *TravelURL, TRAVEL_Absolute);
	return URL.Host.IsEmpty() ? URL.Map : StationMapName();
}

const TCHAR* UPDLoadingScreenSubsystem::TextKey(bool bStartup, const FString& MapName, bool bReturningToStation)
{
	return bStartup ? TEXT("Loading.Startup") : DestinationKey(MapName, bReturningToStation);
}

void UPDLoadingScreenSubsystem::HandlePreLoadMap(const FWorldContext& Context, const FString& MapName)
{
	if (Context.OwningGameInstance != GetGameInstance())
	{
		return;
	}
	bInLoadMap = true;
	if (!bFirstMapReady && !GetDefault<UPDUISettings>()->bShowLoadingScreenOnStartup)
	{
		// 처음 실행 로딩창을 끄면 시작 로고 영상이나 엔진 시작 화면이 대신한다.
		return;
	}
	if (bShowing)
	{
		SetDestination(MapName);
	}
	else
	{
		Show(MapName);
	}
	// 이 뒤로 게임 스레드가 맵을 읽느라 멈추므로, 로딩창이 바로 보이도록 화면을 한 번 그린다.
	if (bShowing && GetDefault<UPDUISettings>()->bDrawLoadingScreenBeforeMapLoad && FSlateApplication::IsInitialized())
	{
		FSlateApplication::Get().Tick();
	}
}

void UPDLoadingScreenSubsystem::HandlePostLoadMap(UWorld* World)
{
	if (World && World->GetGameInstance() == GetGameInstance())
	{
		bInLoadMap = false;
	}
}

void UPDLoadingScreenSubsystem::HandleSeamlessTravelStart(UWorld* World, const FString& MapName)
{
	if (!World || World->GetGameInstance() != GetGameInstance())
	{
		return;
	}
	if (bShowing)
	{
		SetDestination(MapName);
	}
	else
	{
		Show(MapName);
	}
}

bool UPDLoadingScreenSubsystem::IsLoading(FString& OutMapName) const
{
	const UGameInstance* Instance = GetGameInstance();
	const FWorldContext* Context = Instance ? Instance->GetWorldContext() : nullptr;
	if (!Context)
	{
		return false;
	}
	if (bInLoadMap)
	{
		OutMapName = DestinationMap;
		return true;
	}
	if (!Context->TravelURL.IsEmpty())
	{
		OutMapName = DestinationFromTravelURL(Context->TravelURL);
		return true;
	}
	if (Context->PendingNetGame)
	{
		// 방장 서버에 접속하는 중이다(방 참가). 서버 주소에는 맵 이름이 없으므로 도착지인 정거장으로 본다.
		OutMapName = StationMapName();
		return true;
	}
	UWorld* World = Context->World();
	if (!World)
	{
		return true;
	}
	if (World->IsInSeamlessTravel())
	{
		OutMapName = DestinationMap;
		return true;
	}
	// 새 맵의 GameState(클라이언트는 복제)와 로컬 컨트롤러가 준비될 때까지 덮어 둔다.
	if (!World->HasBegunPlay() || !World->GetGameState())
	{
		return true;
	}
	return Instance->GetFirstLocalPlayerController(World) == nullptr;
}

bool UPDLoadingScreenSubsystem::IsReturningToStation() const
{
	const UGameInstance* Instance = GetGameInstance();
	const UPDGameFlowSubsystem* Flow = Instance ? Instance->GetSubsystem<UPDGameFlowSubsystem>() : nullptr;
	return Flow && Flow->GetFlowState() == EPDGameFlowState::ReturningToStation;
}

void UPDLoadingScreenSubsystem::Show(const FString& MapName)
{
	UGameInstance* Instance = GetGameInstance();
	UGameViewportClient* Viewport = Instance ? Instance->GetGameViewportClient() : nullptr;
	if (!Viewport)
	{
		return;
	}
	if (!Screen)
	{
		TSubclassOf<UUserWidget> Class = GetDefault<UPDUISettings>()->LoadingScreenClass.LoadSynchronous();
		if (!Class)
		{
			Class=LoadClass<UPDLoadingScreenWidget>(nullptr,TEXT("/Game/PADO/UI/Loading/WBP_LoadingScreen.WBP_LoadingScreen_C"));
			if (!Class) Class=UPDLoadingScreenWidget::StaticClass();
		}
		// 맵이 바뀌어도 사라지지 않도록 GameInstance를 주인으로 만든다.
		Screen = UUserWidget::CreateWidgetInstance(*Instance, Class, NAME_None);
	}
	if (!Screen)
	{
		UE_LOG(LogPDUI, Warning, TEXT("Loading screen widget could not be created."));
		return;
	}
	SetDestination(MapName);
	ScreenSlate = Screen->TakeWidget();
	Viewport->AddViewportWidgetContent(ScreenSlate.ToSharedRef(), PDLoadingScreen::ViewportZOrder);
	bShowing = true;
	ShownAt = FPlatformTime::Seconds();
	ReadyAt = 0.0;
	UE_LOG(LogPDUI, Log, TEXT("Loading screen shown (%s)."), *DestinationMap);
}

void UPDLoadingScreenSubsystem::ShowForTravel(const FString& MapName)
{
	if (bShowing)
	{
		SetDestination(MapName);
	}
	else
	{
		Show(MapName);
	}
	if (bShowing && FSlateApplication::IsInitialized())
	{
		FSlateApplication::Get().Tick();
	}
}

void UPDLoadingScreenSubsystem::Hide()
{
	if (!bShowing)
	{
		return;
	}
	const UGameInstance* Instance = GetGameInstance();
	if (UGameViewportClient* Viewport = Instance ? Instance->GetGameViewportClient() : nullptr; Viewport && ScreenSlate)
	{
		Viewport->RemoveViewportWidgetContent(ScreenSlate.ToSharedRef());
	}
	ScreenSlate.Reset();
	if (UPDLoadingScreenWidget* Widget = Cast<UPDLoadingScreenWidget>(Screen))
	{
		Widget->SetRaidResult({});
	}
	bShowing = false;
	UE_LOG(LogPDUI, Log, TEXT("Loading screen hidden."));
}

void UPDLoadingScreenSubsystem::SetDestination(const FString& MapName)
{
	if (!MapName.IsEmpty())
	{
		DestinationMap = MapName;
	}
	const TCHAR* Key = TextKey(!bFirstMapReady && !bPreview, DestinationMap, IsReturningToStation());
	const bool bHasRaidResult = !bPreview && RaidResult.IsSet();
	const bool bRaidReturn = bHasRaidResult
		&& FCString::Strcmp(DestinationKey(DestinationMap, true), TEXT("Loading.ReturnToStation")) == 0;
	if (UPDLoadingScreenWidget* Widget = Cast<UPDLoadingScreenWidget>(Screen))
	{
		Widget->SetDestinationText(UPDLoadingScreenWidget::Text(bRaidReturn ? TEXT("Loading.ReturnToStation") : Key));
		Widget->SetRaidResult(bRaidReturn && !bRaidResultAcknowledged ? RaidResult : TOptional<bool>());
	}
	if (bHasRaidResult && (bRaidReturn || FCString::Strcmp(Key, TEXT("Loading.ToMainMenu")) == 0))
	{
		if (ULocalPlayer* Player = GetGameInstance()->GetFirstGamePlayer())
		{
			if (UPDUISubsystem* UI = Player->GetSubsystem<UPDUISubsystem>())
			{
				UI->DismissRaidResult();
			}
		}
	}
}

namespace PDLoadingScreen
{
	void PreviewLoadingScreen(const TArray<FString>& Args, UWorld* World)
	{
		UGameInstance* Instance = World ? World->GetGameInstance() : nullptr;
		UPDLoadingScreenSubsystem* Loading = Instance ? Instance->GetSubsystem<UPDLoadingScreenSubsystem>() : nullptr;
		if (!Loading || Args.IsEmpty())
		{
			UE_LOG(LogPDUI, Warning, TEXT("Usage: PD.UI.Loading <Show|Hide> [MapName] (needs a running game)"));
			return;
		}
		Loading->SetPreview(Args[0].Equals(TEXT("Show"), ESearchCase::IgnoreCase), Args.Num() > 1 ? Args[1] : FString());
	}

	static FAutoConsoleCommandWithWorldAndArgs PreviewCommand(
		TEXT("PD.UI.Loading"),
		TEXT("Shows or hides the map loading screen for design review. Usage: PD.UI.Loading <Show|Hide> [MapName]"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&PreviewLoadingScreen));
}
