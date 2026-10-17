#include "PDBigOne.h"

#include "PDBigOneAIController.h"
#include "PADO/AI/Boss/PDBossArena.h"
#include "PADO/AbilitySystem/Attribute/PDHealthAttributeSet.h"
#include "PADO/AbilitySystem/Component/PDAbilitySystemComponent.h"

APDBigOne::APDBigOne(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	PrimaryActorTick.bCanEverTick = false;
	AIControllerClass = APDBigOneAIController::StaticClass();
	AutoPossessAI = EAutoPossessAI::PlacedInWorldOrSpawned;
}

void APDBigOne::BeginPlay()
{
	// 공통 기반이 피해 참여를 먼저 기록하도록 Super 이후에 구독한다.
	Super::BeginPlay();
	// 캡슐 중심이 아닌 발 위치를 저장한다. 큰 캡슐의 중심은 NavMesh 투영 범위를 벗어나 복귀 경로를 찾지 못한다.
	HomeLocation = GetNavAgentLocation();
	if (!HasAuthority()) return;
	if (!IsValid(Arena))
	{
		UE_LOG(LogTemp, Warning, TEXT("%s: Boss Arena is not assigned."), *GetName());
	}
	if (const UPDAbilitySystemComponent* ASC = GetPDAbilitySystemComponent())
	{
		if (const UPDHealthAttributeSet* HealthSet = ASC->GetSet<UPDHealthAttributeSet>())
		{
			DamagedHandle = HealthSet->OnDamaged.AddUObject(this, &ThisClass::HandleDamaged);
		}
	}
}

void APDBigOne::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (const UPDAbilitySystemComponent* ASC = GetPDAbilitySystemComponent())
	{
		if (const UPDHealthAttributeSet* HealthSet = ASC->GetSet<UPDHealthAttributeSet>())
		{
			HealthSet->OnDamaged.Remove(DamagedHandle);
		}
	}
	Super::EndPlay(EndPlayReason);
}

bool APDBigOne::IsInsideArena(const FVector& Location) const
{
	return IsValid(Arena) && Arena->ContainsLocation2D(Location);
}

void APDBigOne::HandleDamaged(AActor* DamageInstigator, AActor* EffectCauser,
	const FGameplayEffectSpec& EffectSpec, const float Damage, const float OldHealth, const float NewHealth)
{
	if (!HasAuthority() || Damage <= 0.0f || NewHealth <= 0.0f || !IsAlive()) return;
	// 잠듦: 첫 유효 피격으로 기상한다. 기상 3초 대기는 StateTree가 맡고, 추가 피격은 다시 시작하지 않는다.
	// 복귀 중: 기존 체력과 참여 기록으로 전투를 재개한다.
	const EPDBossEncounterPhase Phase = GetEncounterPhase();
	if (Phase == EPDBossEncounterPhase::Dormant || Phase == EPDBossEncounterPhase::Returning)
	{
		SetEncounterPhase(EPDBossEncounterPhase::Engaged);
	}
}
