// APDBigOne 구현 중 도약·돌진 중과 종료 후 Pawn 겹침 완화: 응답 전환·복제·겹침 확인·복구
#include "PDBigOne.h"

#include "Components/CapsuleComponent.h"
#include "Engine/OverlapResult.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "TimerManager.h"

namespace PDBigOneRules
{
	/** 착지 후 겹침 해소 확인 주기. */
	constexpr float OverlapGraceCheckInterval = 0.1f;
}

// ---------------------------------------------------------------------------
// 도약 중·착지 후 Pawn 겹침 완화

void APDBigOne::SetPawnOverlapGrace(const bool bEnable)
{
	if (bPawnOverlapGrace == bEnable) return;
	bPawnOverlapGrace = bEnable;
	ApplyPawnCollisionResponse();
	ForceNetUpdate();
}

void APDBigOne::ApplyPawnCollisionResponse()
{
	// 완화 중에도 Overlap으로 두어 겹침은 계속 감지되고, 막지만 않는다.
	GetCapsuleComponent()->SetCollisionResponseToChannel(ECC_Pawn,
		bPawnOverlapGrace ? ECR_Overlap : DefaultPawnResponse.GetValue());
}

void APDBigOne::OnRep_PawnOverlapGrace()
{
	ApplyPawnCollisionResponse();
}

void APDBigOne::BeginPawnOverlapGraceCheck()
{
	if (!HasAuthority() || !bPawnOverlapGrace) return;
	GetWorldTimerManager().SetTimer(OverlapGraceTimer, this, &ThisClass::CheckPawnOverlapGrace,
		PDBigOneRules::OverlapGraceCheckInterval, true);
	CheckPawnOverlapGrace();
}

void APDBigOne::CheckPawnOverlapGrace()
{
	// 낙하 중 사망한 경우: 이동과 캡슐 충돌이 꺼지므로 더 확인하지 않는다.
	if (IsDead())
	{
		EndPawnOverlapGrace();
		return;
	}
	// 비행·낙하·돌진 중에는 복구하지 않는다. 공중에서 복구하면 내려오면서 플레이어 위에 겹칠 수 있고,
	// 돌진 중 복구하면 플레이어가 보스 몸에 막힌다. Landed가 오지 않아도 낙하가 끝나면 이 확인이 이어서 복구한다.
	if (bLeapFlying || bCharging || GetCharacterMovement()->IsFalling() || GetCharacterMovement()->IsFlying()) return;
	if (IsOverlappingAnyPlayer()) return;
	EndPawnOverlapGrace();
}

void APDBigOne::EndPawnOverlapGrace()
{
	GetWorldTimerManager().ClearTimer(OverlapGraceTimer);
	SetPawnOverlapGrace(false);
}

bool APDBigOne::IsOverlappingAnyPlayer() const
{
	// 캡슐의 충돌 응답과 관계없이 Pawn 오브젝트를 직접 질의한다.
	const UCapsuleComponent* Capsule = GetCapsuleComponent();
	TArray<FOverlapResult> Overlaps;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(PDBigOneOverlapGrace), false, this);
	GetWorld()->OverlapMultiByObjectType(Overlaps, Capsule->GetComponentLocation(), Capsule->GetComponentQuat(),
		FCollisionObjectQueryParams(ECC_Pawn), Capsule->GetCollisionShape(), Params);
	for (const FOverlapResult& Overlap : Overlaps)
	{
		const APawn* Pawn = Cast<APawn>(Overlap.GetActor());
		if (Pawn && Pawn->IsPlayerControlled()) return true;
	}
	return false;
}
