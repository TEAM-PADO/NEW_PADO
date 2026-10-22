#include "PADO/Character/PDRunNoiseComponent.h"

#include "AbilitySystemGlobals.h"
#include "Engine/World.h"
#include "Perception/AISense_Hearing.h"
#include "TimerManager.h"
#include "TPSCharacterMovementComponent.h"
#include "PADO/AbilitySystem/Rules/PDUserValueRules.h"
#include "PADO/AbilitySystem/Tag/PDAbilityGameplayTags.h"
#include "PADO/Character/PDCharacterBase.h"

const FName UPDRunNoiseComponent::NoiseTag(TEXT("Run"));

UPDRunNoiseComponent::UPDRunNoiseComponent()
{
}

void UPDRunNoiseComponent::BeginPlay()
{
	Super::BeginPlay();
	if (GetOwner() && GetOwner()->HasAuthority())
	{
		GetWorld()->GetTimerManager().SetTimer(Timer, this, &UPDRunNoiseComponent::ReportNoise, Interval, true);
	}
}

void UPDRunNoiseComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (const UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(Timer);
	}
	Super::EndPlay(EndPlayReason);
}

bool UPDRunNoiseComponent::IsMakingNoise() const
{
	const APDCharacterBase* Body = Cast<APDCharacterBase>(GetOwner());
	const UTPSCharacterMovementComponent* Movement =
		Body ? Cast<UTPSCharacterMovementComponent>(Body->GetCharacterMovement()) : nullptr;
	return Movement && Body->IsAlive() && Movement->IsMovingOnGround() && !Movement->IsCrouching()
		&& !Movement->IsWalkingRequested() && !Movement->IsAimingRequested()
		&& Body->GetVelocity().Size2D() > Movement->WalkingSpeed;
}

float UPDRunNoiseComponent::GetRadius() const
{
	// 달리기 소리는 아이템 값이 아니라 분류 조건이 없는 규칙만 붙는다.
	return UPDUserValueRules::Resolve(TAG_PD_Value_RunNoiseRadius, Radius, FGameplayTagContainer(),
		UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(GetOwner()));
}

void UPDRunNoiseComponent::ReportNoise()
{
	const float NoiseRadius = GetRadius();
	if (!IsMakingNoise() || NoiseRadius <= 0.0f) return;
	AActor* Body = GetOwner();
	UAISense_Hearing::ReportNoiseEvent(this, Body->GetActorLocation(), 1.0f, Body, NoiseRadius, NoiseTag);
}
