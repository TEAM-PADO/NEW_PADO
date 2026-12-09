#include "PADO/AbilitySystem/Definition/PDTimedActionDefinition.h"

#include "PADO/AbilitySystem/Ability/PDGA_TimedAction.h"
#include "PADO/AbilitySystem/Targeting/PDActionTargeting.h"
#include "Animation/AnimMontage.h"
#include "Sound/SoundBase.h"
#include "UObject/ConstructorHelpers.h"

UPDTimedActionDefinition::UPDTimedActionDefinition()
{
	// 지금 Timed Action은 회복품만 쓴다. 회복 주사 소리를 기본으로 둔다(2026-12-07 연결).
	static ConstructorHelpers::FObjectFinder<USoundBase> HealAudio(
		TEXT("/Game/PADO/Audio/Heal/SW_Heal_StabPush.SW_Heal_StabPush"));
	StartSound = HealAudio.Object;

	// 회복 주사 사용 동작(영상 모캡, 상체 슬롯). 사용 시간에 맞춰 재생률을 조절해 튼다(2026-12-07 연결).
	static ConstructorHelpers::FObjectFinder<UAnimMontage> UseMontage(
		TEXT("/Game/PADO/Mocap/Video20261207/AM_Injector_Use_VideoMocap.AM_Injector_Use_VideoMocap"));
	ActionMontage.Montage = UseMontage.Object;

	// 팀원에게 쓸 때는 손 뻗는 동작을 상체에만 입힌다(소생 동작에서 만든 상체 몽타주, 2026-12-07 사용자 선택).
	static ConstructorHelpers::FObjectFinder<UAnimMontage> OtherMontage(
		TEXT("/Game/PADO/Player/Anims/MHC/Revive/AM_TeammateHeal_Reach_Upper.AM_TeammateHeal_Reach_Upper"));
	OtherTargetMontage = OtherMontage.Object;
}

TSubclassOf<UPDGA_Base> UPDTimedActionDefinition::GetAbilityClass() const
{
	return UPDGA_TimedAction::StaticClass();
}

bool UPDTimedActionDefinition::ValidateLifecycle(FString& OutError) const
{
	// 사용 동작은 사용 시간에 맞춰 늘이거나 줄여 틀 뿐이고, 위치는 이동이 정한다. 섹션 점프는 쓰지 않는다.
	if (IsValid(ActionMontage.Montage) &&
		(ActionMontage.Montage->HasRootMotion() || !ActionMontage.StartSection.IsNone()))
	{
		OutError = TEXT("Timed Action의 몽타주는 루트 모션 없이 처음부터 재생해야 합니다.");
		return false;
	}
	if (IsValid(OtherTargetMontage) && OtherTargetMontage->HasRootMotion())
	{
		OutError = TEXT("Timed Action의 OtherTargetMontage는 루트 모션이 없어야 합니다.");
		return false;
	}

	if (!ActionTargeting || !ActionTargeting->IsA<UPDInstantActionTargeting>())
	{
		OutError = TEXT("Timed Action은 완료 순간에 대상을 정하는 Instant Targeting이 필요합니다.");
		return false;
	}

	if (Duration <= 0.0f || CheckInterval <= 0.0f)
	{
		OutError = TEXT("Timed Action의 Duration과 CheckInterval은 0보다 커야 합니다.");
		return false;
	}

	return true;
}
