#include "Tutorial/PDTutorialSubsystem.h"

#include "Engine/Engine.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/PackageName.h"
#include "Misc/Parse.h"
#include "Settings/PDGameUserSettings.h"
#include "TimerManager.h"
#include "UI/PDUILog.h"
#include "UI/PDUISettings.h"

namespace PDTutorial
{
	/** PIE에서는 메인 메뉴 작업을 막지 않도록 기본으로 끈다. 첫 실행 흐름을 PIE에서 확인할 때만 1로 켠다. */
	static TAutoConsoleVariable<bool> CVarFirstRunInPIE(
		TEXT("pd.Tutorial.FirstRunInPIE"),
		false,
		TEXT("PIE에서 메인 메뉴를 열 때도 첫 실행 튜토리얼 이동을 적용합니다."));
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
	if (!OpenConfiguredMap(WorldContextObject, GetDefault<UPDUISettings>()->MainMenuMap))
	{
		UE_LOG(LogPDUI, Error, TEXT("PD.Tutorial: cannot resolve the main menu map after the tutorial."));
	}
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

bool UPDTutorialSubsystem::ShouldRedirectToTutorial(const UWorld* World) const
{
	if (!GetDefault<UPDUISettings>()->bEnableFirstRunTutorial)
	{
		return false;
	}
	if (!World || !World->IsGameWorld() || World->GetNetMode() != NM_Standalone)
	{
		return false;
	}
	if (World->WorldType == EWorldType::PIE && !PDTutorial::CVarFirstRunInPIE.GetValueOnGameThread())
	{
		return false;
	}
	// 자동화 테스트·무인 실행과 명시적 -NoTutorial 실행은 메인 메뉴를 그대로 쓴다.
	if (FApp::IsUnattended() || GIsAutomationTesting || FParse::Param(FCommandLine::Get(), TEXT("NoTutorial")))
	{
		return false;
	}
	const UPDGameUserSettings* Settings = UPDGameUserSettings::Get();
	return Settings && !Settings->IsTutorialCompleted() && !GetDefault<UPDUISettings>()->TutorialMap.IsNone();
}

bool UPDTutorialSubsystem::OpenConfiguredMap(const UObject* WorldContextObject, const FName MapName)
{
	FString PackageName;
	if (!WorldContextObject || MapName.IsNone() || !FPackageName::SearchForPackageOnDisk(MapName.ToString(), &PackageName))
	{
		return false;
	}
	UGameplayStatics::OpenLevel(WorldContextObject, FName(PackageName), true);
	return true;
}
