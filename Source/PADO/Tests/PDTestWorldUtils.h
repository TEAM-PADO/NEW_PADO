#pragma once

#if WITH_DEV_AUTOMATION_TESTS

#include "CoreMinimal.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "TimerManager.h"
#include "UObject/Package.h"

namespace PDTestWorldUtils
{
	/**
	 * 자동화 테스트용 Game World다. 액터 초기화를 거치지 않으므로 스폰해도
	 * InitializeComponent와 PostInitializeComponents가 돌지 않고, 인터페이스
	 * 이벤트(ProcessEvent)도 실행되지 않는다.
	 */
	inline UWorld* CreateTestWorld(FWorldContext*& OutWorldContext)
	{
		const FName WorldName = MakeUniqueObjectName(
			nullptr,
			UWorld::StaticClass(),
			TEXT("PDTestWorld"),
			EUniqueObjectNameOptions::GloballyUnique);
		UWorld* World = UWorld::CreateWorld(
			EWorldType::Game,
			false,
			WorldName,
			GetTransientPackage());
		OutWorldContext = World
			? &GEngine->CreateNewWorldContext(EWorldType::Game)
			: nullptr;
		if (OutWorldContext)
		{
			OutWorldContext->SetCurrentWorld(World);
		}
		return World;
	}

	/**
	 * 액터 초기화까지 마친 World다. 이후 스폰은 실제 게임처럼
	 * InitializeComponent와 PostInitializeComponents를 거치고, 파괴하면 EndPlay가
	 * 돈다. Epic의 GAS 테스트와 같은 준비 방식이다.
	 */
	inline UWorld* CreateInitializedTestWorld(FWorldContext*& OutWorldContext)
	{
		UWorld* World = CreateTestWorld(OutWorldContext);
		if (World)
		{
			World->InitializeActorsForPlay(FURL());
		}
		return World;
	}

	/**
	 * 타이머만 진행한다. FTimerManager는 틱 밖에서 건 타이머를 다음 틱에 활성화하고,
	 * 같은 프레임에 두 번 돌지 않는다. 빈 틱으로 먼저 활성화한 뒤 시간을 보낸다.
	 */
	inline void AdvanceTimers(UWorld& World, float Seconds)
	{
		++GFrameCounter;
		World.GetTimerManager().Tick(UE_KINDA_SMALL_NUMBER);
		++GFrameCounter;
		World.GetTimerManager().Tick(Seconds);
	}

	inline void DestroyTestWorld(UWorld* World)
	{
		if (!World)
		{
			return;
		}
		World->DestroyWorld(false);
		GEngine->DestroyWorldContext(World);
	}
}

#endif
