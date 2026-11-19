// 포함 기능
// - 옥토 자동 테스트 공용 준비: 옥토 + 전용 AIController(StateTree 시작 없음), 컨트롤러가 빙의한 플레이어, 플레이어 ASC.
#pragma once

#if WITH_DEV_AUTOMATION_TESTS

#include "CoreMinimal.h"
#include "Tests/PDCharacterTestUtils.h"
#include "AI/Boss/Octo/PDOcto.h"
#include "AI/Boss/Octo/PDOctoAIController.h"
#include "Character/PDPlayerState.h"
#include "GameFramework/PlayerController.h"
#include "TPSCharacterBase.h"

namespace PDOctoTestUtils
{
	/** 원점에 +X를 보는 옥토와 그 컨트롤러. 시험이 StateTree 대신 태스크를 직접 부르도록 StateTree는 시작하지 않는다. */
	inline APDOctoAIController* SpawnOcto(UWorld& World, APDOcto*& OutOcto)
	{
		OutOcto = World.SpawnActorDeferred<APDOcto>(APDOcto::StaticClass(), FTransform::Identity, nullptr, nullptr,
			ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
		if (!OutOcto) return nullptr;
		OutOcto->AutoPossessAI = EAutoPossessAI::Disabled;
		OutOcto->FinishSpawning(FTransform::Identity);
		APDOctoAIController* AI = World.SpawnActorDeferred<APDOctoAIController>(APDOctoAIController::StaticClass(),
			FTransform::Identity, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
		if (!AI) return nullptr;
		AI->SetSkipStateTreeStartForTests(true);
		AI->FinishSpawning(FTransform::Identity);
		AI->Possess(OutOcto);
		return AI;
	}

	/** 플레이어 컨트롤러가 빙의한 플레이어 몸(표적 자격·근접 판정 대상). */
	inline ATPSCharacterBase* SpawnPossessedPlayer(UWorld& World, const FActorSpawnParameters& Spawn, const FVector& Location)
	{
		ATPSCharacterBase* Player = PDCharacterTestUtils::SpawnPlayerCharacter(&World, Location);
		APlayerController* Controller = World.SpawnActor<APlayerController>(Spawn);
		if (!Player || !Controller) return nullptr;
		Controller->Possess(Player);
		return Player;
	}

	inline UPDAbilitySystemComponent* GetPlayerASC(const ATPSCharacterBase& Player)
	{
		const APDPlayerState* State = Cast<APDPlayerState>(Player.GetPlayerState());
		return State ? State->GetPDAbilitySystemComponent() : nullptr;
	}
}

#endif
