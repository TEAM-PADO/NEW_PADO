#include "Tutorial/PDTutorialSubsystem.h"

#include "Engine/Engine.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/PackageName.h"
#include "Misc/Parse.h"
#include "Core/GameFlow/PDGameFlowSettings.h"
#include "Settings/PDGameUserSettings.h"
#include "TimerManager.h"
#include "UI/PDUILog.h"
#include "UI/PDUISettings.h"
#include "UI/Loading/PDLoadingScreenSubsystem.h"
#include "Engine/GameInstance.h"
#include "UI/Tutorial/PDTutorialHUDWidget.h"
#include "Engine/DataTable.h"
#include "Tutorial/Struct/PDTutorialLine.h"
#include "GameFramework/PlayerController.h"

namespace PDTutorial
{
	/** PIE에서는 메인 메뉴 작업을 막지 않도록 기본으로 끈다. 첫 실행 흐름을 PIE에서 확인할 때만 1로 켠다. */
	static TAutoConsoleVariable<bool> CVarFirstRunInPIE(
		TEXT("pd.Tutorial.FirstRunInPIE"),
		false,
		TEXT("PIE에서 메인 메뉴를 열 때도 첫 실행 튜토리얼 이동을 적용합니다."));

	/** 시험용: 튜토리얼 완료 기록을 지운다. 다음에 메인 메뉴가 처음 열릴 때(다음 실행) 다시 튜토리얼로 간다. */
	static FAutoConsoleCommand ResetCommand(
		TEXT("PD.Tutorial.Reset"),
		TEXT("튜토리얼 완료 기록을 지웁니다. 다음 실행에서 첫 실행 튜토리얼이 다시 열립니다."),
		FConsoleCommandDelegate::CreateLambda([]
		{
			if (UPDGameUserSettings* Settings = UPDGameUserSettings::Get())
			{
				Settings->ResetTutorialCompleted();
				UE_LOG(LogPDUI, Display, TEXT("PD.Tutorial.Reset: tutorial completion cleared."));
			}
		}));
}

void UPDTutorialSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	PostLoadMapHandle = FCoreUObjectDelegates::PostLoadMapWithWorld.AddUObject(this, &ThisClass::HandlePostLoadMap);
}

void UPDTutorialSubsystem::Deinitialize()
{
	FCoreUObjectDelegates::PostLoadMapWithWorld.Remove(PostLoadMapHandle);
	PostLoadMapHandle.Reset();
	Super::Deinitialize();
}

bool UPDTutorialSubsystem::IsTutorialCompleted()
{
	const UPDGameUserSettings* Settings = UPDGameUserSettings::Get();
	return Settings && Settings->IsTutorialCompleted();
}

void UPDTutorialSubsystem::CompleteTutorialAndReturnToMenu(const UObject* WorldContextObject)
{
	if (UPDGameUserSettings* Settings = UPDGameUserSettings::Get())
	{
		Settings->MarkTutorialCompleted();
	}
	else
	{
		UE_LOG(LogPDUI, Warning, TEXT("PD.Tutorial: GameUserSettings is not UPDGameUserSettings; completion was not saved."));
	}
	const FName MenuMap = GetDefault<UPDUISettings>()->MainMenuMap;
	if (!OpenConfiguredMap(WorldContextObject, MenuMap))
	{
		UE_LOG(LogPDUI, Error, TEXT("PD.Tutorial: cannot resolve the main menu map after the tutorial."));
		return;
	}
	// 시네마틱이 끝나 카메라가 돌아온 월드가 보이지 않도록 이동을 부른 이 프레임에 로딩창을 덮는다.
	const UWorld* World = GEngine ? GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::ReturnNull) : nullptr;
	if (UPDLoadingScreenSubsystem* Loading = World && World->GetGameInstance() ? World->GetGameInstance()->GetSubsystem<UPDLoadingScreenSubsystem>() : nullptr)
	{
		Loading->ShowForTravel(MenuMap.ToString());
	}
}

void UPDTutorialSubsystem::PlayTutorialLines(const UObject* WorldContextObject, const TArray<FName>& LineIds)
{
	UWorld* World = GEngine ? GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::ReturnNull) : nullptr;
	UGameInstance* Instance = World ? World->GetGameInstance() : nullptr;
	UPDTutorialSubsystem* Self = Instance ? Instance->GetSubsystem<UPDTutorialSubsystem>() : nullptr;
	APlayerController* Controller = Instance ? Instance->GetFirstLocalPlayerController(World) : nullptr;
	if (!Self || !Controller) return;
	if (Self->PlayedLinesWorld.Get() != World)
	{
		Self->PlayedLineIds.Reset();
		Self->PlayedLinesWorld = World;
	}
	TArray<FName> Fresh;
	for (const FName& Id : LineIds)
	{
		if (!Self->PlayedLineIds.Contains(Id))
		{
			Self->PlayedLineIds.Add(Id);
			Fresh.Add(Id);
		}
	}
	if (Fresh.IsEmpty()) return;
	if (UPDTutorialHUDWidget* HUD = Self->FindOrCreateHUD(Controller))
	{
		HUD->EnqueueLines(ResolveLines(Fresh, nullptr));
	}
}

void UPDTutorialSubsystem::CutTutorialRadio(const UObject* WorldContextObject)
{
	UWorld* World = GEngine ? GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::ReturnNull) : nullptr;
	UGameInstance* Instance = World ? World->GetGameInstance() : nullptr;
	UPDTutorialSubsystem* Self = Instance ? Instance->GetSubsystem<UPDTutorialSubsystem>() : nullptr;
	APlayerController* Controller = Instance ? Instance->GetFirstLocalPlayerController(World) : nullptr;
	if (UPDTutorialHUDWidget* HUD = Self && Controller ? Self->FindOrCreateHUD(Controller) : nullptr)
	{
		HUD->CutRadio();
	}
}

bool UPDTutorialSubsystem::StartTutorialFromMenu(const UObject* WorldContextObject)
{
	const FName TutorialMap = GetDefault<UPDUISettings>()->TutorialMap;
	if (!OpenConfiguredMap(WorldContextObject, TutorialMap))
	{
		UE_LOG(LogPDUI, Error, TEXT("PD.Tutorial: cannot open the tutorial map from the main menu."));
		return false;
	}
	UE_LOG(LogPDUI, Log, TEXT("PD.Tutorial: starting the tutorial from the main menu."));
	const UWorld* World = GEngine ? GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::ReturnNull) : nullptr;
	if (UPDLoadingScreenSubsystem* Loading = World && World->GetGameInstance() ? World->GetGameInstance()->GetSubsystem<UPDLoadingScreenSubsystem>() : nullptr)
	{
		Loading->ShowForTravel(TutorialMap.ToString());
	}
	return true;
}

void UPDTutorialSubsystem::RestartTutorialAfterDeath(const UObject* WorldContextObject, const float RestartDelaySeconds)
{
	UWorld* World = GEngine ? GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::ReturnNull) : nullptr;
	if (!World) return;
	UE_LOG(LogPDUI, Log, TEXT("PD.Tutorial: player died, restarting the tutorial in %.1fs."), RestartDelaySeconds);
	FTimerHandle Handle;
	TWeakObjectPtr<UWorld> WeakWorld = World;
	World->GetTimerManager().SetTimer(Handle, FTimerDelegate::CreateLambda([WeakWorld]()
	{
		UWorld* Current = WeakWorld.Get();
		if (!Current) return;
		const FName TutorialMap = GetDefault<UPDUISettings>()->TutorialMap;
		if (!OpenConfiguredMap(Current, TutorialMap))
		{
			UE_LOG(LogPDUI, Error, TEXT("PD.Tutorial: cannot reopen the tutorial map after death."));
			return;
		}
		if (UPDLoadingScreenSubsystem* Loading = Current->GetGameInstance() ? Current->GetGameInstance()->GetSubsystem<UPDLoadingScreenSubsystem>() : nullptr)
		{
			Loading->ShowForTravel(TutorialMap.ToString());
		}
	}), FMath::Max(RestartDelaySeconds, 0.1f), false);
}

bool UPDTutorialSubsystem::IsTutorialMapName(const FString& MapName, const FName TutorialMap)
{
	if (TutorialMap.IsNone()) return false;
	const FString Wanted = FPackageName::GetShortName(TutorialMap.ToString());
	// PIE 월드 이름은 UEDPIE_<n>_ 접두사가 붙는다. 다른 맵이 이름 끝만 같아지지 않도록 접두사를 떼고 비교한다.
	FString Name = FPackageName::GetShortName(MapName);
	if (Name.StartsWith(TEXT("UEDPIE_")))
	{
		int32 Separator = INDEX_NONE;
		if (Name.RightChop(7).FindChar(TEXT('_'), Separator)) Name.RightChopInline(7 + Separator + 1);
	}
	return Name.Equals(Wanted, ESearchCase::IgnoreCase);
}

bool UPDTutorialSubsystem::IsTutorialWorld(const UObject* WorldContextObject)
{
	const UWorld* World = GEngine ? GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::ReturnNull) : nullptr;
	return World && IsTutorialMapName(World->GetMapName(), GetDefault<UPDUISettings>()->TutorialMap);
}

UPDTutorialHUDWidget* UPDTutorialSubsystem::FindOrCreateHUD(APlayerController* PlayerController)
{
	if (!PlayerController || !PlayerController->IsLocalController()) return nullptr;
	if (UPDTutorialHUDWidget* Existing = HUD.Get();
		Existing && Existing->GetOwningPlayer() == PlayerController && Existing->IsInViewport())
	{
		return Existing;
	}
	TSubclassOf<UPDTutorialHUDWidget> Class = GetDefault<UPDUISettings>()->TutorialHUDClass.LoadSynchronous();
	if (!Class)
	{
		// WBP가 없어도 기본 레이아웃으로 자막과 키 안내를 보여 준다.
		UE_LOG(LogPDUI, Warning, TEXT("PD.Tutorial: TutorialHUDClass is not set or failed to load; using the native default layout."));
		Class = UPDTutorialHUDWidget::StaticClass();
	}
	UPDTutorialHUDWidget* Created = CreateWidget<UPDTutorialHUDWidget>(PlayerController, Class);
	if (!Created) return nullptr;
	// 기본 레이아웃(HUD·메뉴)과 별도로 플레이어 화면에 올린다. HUD 층 스택에 넣으면 기존 레이드 HUD가 비활성화된다.
	Created->AddToPlayerScreen(5);
	HUD = Created;
	return Created;
}

TArray<FPDTutorialLine> UPDTutorialSubsystem::ResolveLines(const TArray<FName>& LineIds, const UDataTable* Table)
{
	TArray<FPDTutorialLine> Lines;
	if (!Table) Table = GetDefault<UPDUISettings>()->TutorialLineTable.LoadSynchronous();
	if (!Table || Table->GetRowStruct() != FPDTutorialLine::StaticStruct())
	{
		UE_LOG(LogPDUI, Warning, TEXT("PD.Tutorial: tutorial line table is missing or has the wrong row struct."));
		return Lines;
	}
	for (const FName& Id : LineIds)
	{
		if (const FPDTutorialLine* Row = Table->FindRow<FPDTutorialLine>(Id, TEXT("PD.Tutorial"), false))
		{
			FPDTutorialLine& Line = Lines.Add_GetRef(*Row);
			Line.Id = Id;
		}
		else
		{
			UE_LOG(LogPDUI, Warning, TEXT("PD.Tutorial: line '%s' is not in %s."), *Id.ToString(), *Table->GetName());
		}
	}
	return Lines;
}

void UPDTutorialSubsystem::HandlePostLoadMap(UWorld* LoadedWorld)
{
	if (!LoadedWorld || LoadedWorld->GetGameInstance() != GetGameInstance() || bFirstMenuChecked)
	{
		return;
	}
	const FName MenuMap = GetDefault<UPDUISettings>()->MainMenuMap;
	if (MenuMap.IsNone() || !LoadedWorld->GetMapName().EndsWith(MenuMap.ToString()))
	{
		return;
	}
	// 메인 메뉴 첫 진입에서 한 번만 판정한다. 세션 종료 후 메뉴 복귀 등에서는 다시 보내지 않는다.
	bFirstMenuChecked = true;
	if (!ShouldRedirectToTutorial(LoadedWorld))
	{
		return;
	}
	UE_LOG(LogPDUI, Display, TEXT("PD.Tutorial: first run detected; opening the tutorial instead of the main menu."));
	// 맵 로드 콜백 안에서 바로 이동하지 않고 다음 틱에 연다.
	TWeakObjectPtr<UWorld> WeakWorld = LoadedWorld;
	LoadedWorld->GetTimerManager().SetTimerForNextTick(FTimerDelegate::CreateWeakLambda(this, [WeakWorld]
	{
		if (UWorld* World = WeakWorld.Get();
			World && !OpenConfiguredMap(World, GetDefault<UPDUISettings>()->TutorialMap))
		{
			UE_LOG(LogPDUI, Error, TEXT("PD.Tutorial: cannot resolve the tutorial map; staying on the main menu."));
		}
	}));
}

bool UPDTutorialSubsystem::ShouldRedirect(const FFirstRunConditions& C)
{
	if (!C.bEnabled || !C.bGameWorld || !C.bStandalone || !C.bHasTutorialMap) return false;
	if (C.bPIE && !C.bAllowInPIE) return false;
	// 에디터 프로세스에서는 PIE(콘솔 변수로 켰을 때)만 허용한다. 패키징 게임·독립 실행(-game)은 에디터 프로세스가 아니다.
	if (C.bEditorProcess && !C.bPIE) return false;
	if (C.bUnattendedOrNoTutorial) return false;
	return !C.bCompleted;
}

bool UPDTutorialSubsystem::ShouldRedirectToTutorial(const UWorld* World) const
{
	if (World)
	{
		const UPDGameUserSettings* UserSettings = UPDGameUserSettings::Get();
		FFirstRunConditions C;
		C.bEnabled = GetDefault<UPDUISettings>()->bEnableFirstRunTutorial;
		C.bGameWorld = World->IsGameWorld();
		C.bStandalone = World->GetNetMode() == NM_Standalone;
		C.bPIE = World->WorldType == EWorldType::PIE;
		C.bAllowInPIE = PDTutorial::CVarFirstRunInPIE.GetValueOnGameThread();
		C.bEditorProcess = GIsEditor;
		C.bUnattendedOrNoTutorial = FApp::IsUnattended() || GIsAutomationTesting || FParse::Param(FCommandLine::Get(), TEXT("NoTutorial"));
		C.bCompleted = !UserSettings || UserSettings->IsTutorialCompleted();
		C.bHasTutorialMap = !GetDefault<UPDUISettings>()->TutorialMap.IsNone();
		return ShouldRedirect(C);
	}
	return false;
}

bool UPDTutorialSubsystem::ResolveMapPackageName(const FName MapName, FString& OutPackageName)
{
	if (MapName.IsNone()) return false;
	const FString Name = MapName.ToString();
	if (!FPackageName::IsShortPackageName(Name))
	{
		OutPackageName = FPackageName::ObjectPathToPackageName(Name);
		return FPackageName::DoesPackageExist(OutPackageName);
	}
	// 패키징 게임(IoStore)에서는 짧은 이름 디스크 검색이 쿠킹된 맵을 찾지 못한다. 게임 흐름 설정에 전체 경로로 적힌 맵과 이름이 같으면 그 경로를 쓴다.
	const UPDGameFlowSettings* Flow = GetDefault<UPDGameFlowSettings>();
	for (const TSoftObjectPtr<UWorld>* Map : {&Flow->MainMenuMap, &Flow->StationMap})
	{
		const FString LongName = Map->ToSoftObjectPath().GetLongPackageName();
		if (!LongName.IsEmpty() && FPackageName::GetShortName(LongName).Equals(Name, ESearchCase::IgnoreCase))
		{
			OutPackageName = LongName;
			return true;
		}
	}
	return FPackageName::SearchForPackageOnDisk(Name, &OutPackageName);
}

bool UPDTutorialSubsystem::OpenConfiguredMap(const UObject* WorldContextObject, const FName MapName)
{
	FString PackageName;
	if (!WorldContextObject || !ResolveMapPackageName(MapName, PackageName))
	{
		return false;
	}
	UGameplayStatics::OpenLevel(WorldContextObject, FName(PackageName), true);
	return true;
}
