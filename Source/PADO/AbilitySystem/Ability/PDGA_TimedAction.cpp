#include "PADO/AbilitySystem/Ability/PDGA_TimedAction.h"

#include "AbilitySystemBlueprintLibrary.h"
#include "AbilitySystemComponent.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "PADO/AbilitySystem/Component/PDAbilitySystemComponent.h"
#include "PADO/AbilitySystem/Definition/PDTimedActionDefinition.h"
#include "PADO/AbilitySystem/Fragment/PDActionExecutionContext.h"
#include "PADO/AbilitySystem/Fragment/PDActionFragment.h"
#include "PADO/AbilitySystem/Fragment/PDRestoreHealthFragment.h"
#include "PADO/AbilitySystem/Rules/PDUserValueRules.h"
#include "PADO/AbilitySystem/Tag/PDAbilityGameplayTags.h"
#include "PADO/AbilitySystem/Targeting/PDActionTargeting.h"
#include "PADO/Character/PDCharacterVoiceComponent.h"
#include "PADO/Item/Animation/PDAnimNotify_UseSound.h"
#include "Animation/AnimMontage.h"
#include "TimerManager.h"
#include "TPSCharacterBase.h"

DEFINE_LOG_CATEGORY_STATIC(LogPDTimedAction, Log, All);

UPDGA_TimedAction::UPDGA_TimedAction()
{
	// 시작 조건, 진행 중 중단, 완료 정산을 모두 서버가 정한다. 되돌릴 예측이 없다.
	NetExecutionPolicy = EGameplayAbilityNetExecutionPolicy::ServerOnly;

	FGameplayTagContainer AssetTags = GetAssetTags();
	AssetTags.AddTag(TAG_PD_Ability_Action_Timed);
	SetAssetTags(AssetTags);

	// 시간 행동은 한 번에 하나다. 다른 행동이 진행 중이면 새 행동을 시작하지 않는다.
	ActivationBlockedTags.AddTag(TAG_PD_State_TimedAction);
}

void UPDGA_TimedAction::ActivateAbility(
	const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo,
	const FGameplayEventData* TriggerEventData)
{
	StopTimers();
	TimedStateHandle.Invalidate();
	EndTargetProgress();
	EndUseMontage(true);
	bHasActivationTarget = TriggerEventData && TriggerEventData->Target != nullptr;

	Super::ActivateAbility(Handle, ActorInfo, ActivationInfo, TriggerEventData);
	if (!IsActive() || IsFinishingAction())
	{
		return;
	}

	const UPDTimedActionDefinition* Definition =
		Cast<UPDTimedActionDefinition>(GetActiveDefinition());
	UWorld* World = GetWorld();
	FString Reason;
	if (!Definition || !World)
	{
		Interrupt(TEXT("Timed Action Definition이나 World가 없습니다."));
		return;
	}
	if (!CanContinue(Reason))
	{
		Interrupt(Reason);
		return;
	}
	if (!BeginActionExecution())
	{
		return;
	}
	{
		const AActor* Avatar = GetAvatarActorFromActorInfo();
		const AActor* Target = bHasActivationTarget ? BuildTargetingContext().ActivationTarget : nullptr;
		bTargetsOther = IsValid(Target) && Target != Avatar;
	}
	UAnimMontage* const UseMontage = ResolveUseMontage(*Definition);
	const bool bFullBodyUse = IsFullBodyMontage(UseMontage);
	// 사용 시간(Value.UseTime)을 사용자 값 규칙으로 보정한다(회복품이면 회복 시간 연구). 진행 막대와 완료 시각이
	// 같은 값을 쓴다. 0 이하 시간은 타이머가 돌지 않으므로 아주 짧은 시간으로 둔다.
	const float Duration = FMath::Max(UE_KINDA_SMALL_NUMBER, UPDUserValueRules::Resolve(
		TAG_PD_Value_UseTime, Definition->Duration, GetCurrentSourceObject(), GetAbilitySystemComponentFromActorInfo()));
	if (UPDAbilitySystemComponent* AbilitySystem =
		Cast<UPDAbilitySystemComponent>(GetAbilitySystemComponentFromActorInfo()))
	{
		// 전신 슬롯 동작 중에는 미끄러지지 않게 멈춘다. 상체 동작이면 사용 중 이동 배율을 따른다.
		TimedStateHandle = AbilitySystem->BeginTimedActionState(Duration, bFullBodyUse ? 0.0f : Definition->MoveSpeedScale);
	}

	BeginTargetProgress(*Definition, Duration);
	BeginUseMontage(*Definition, Duration);
	FTimerManager& Timers = World->GetTimerManager();
	// 시작 소리는 몽타주의 PD Use Sound 노티파이 순간(주사는 바늘이 꽂히는 순간)에 낸다. 몽타주가 사용
	// 시간에 맞춰 늘거나 줄므로 같은 비율의 시각에 낸다. 노티파이가 없으면 바로 낸다.
	const float StartSoundDelay =
		Duration * UPDAnimNotify_UseSound::FindFraction(UseMontage);
	if (StartSoundDelay <= UE_KINDA_SMALL_NUMBER)
	{
		PlayStartSound();
	}
	else
	{
		Timers.SetTimer(StartSoundTimerHandle, this, &UPDGA_TimedAction::PlayStartSound, StartSoundDelay, false);
	}
	Timers.SetTimer(
		CheckTimerHandle,
		this,
		&UPDGA_TimedAction::HandleCheckInterval,
		Definition->CheckInterval,
		true);
	Timers.SetTimer(
		DurationTimerHandle,
		this,
		&UPDGA_TimedAction::HandleDurationElapsed,
		Duration,
		false);
}

void UPDGA_TimedAction::EndAbility(
	const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo,
	bool bReplicateEndAbility,
	bool bWasCancelled)
{
	StopTimers();
	EndTargetProgress();
	EndUseMontage(bWasCancelled);
	// 끝까지 갔으면 소리는 그대로 끝나게 두고, 중간에 끊겼으면 멈춘다.
	if (bStartSoundPlaying && bWasCancelled && ActorInfo && ActorInfo->AvatarActor.IsValid())
	{
		if (UPDCharacterVoiceComponent* Voice =
			ActorInfo->AvatarActor->FindComponentByClass<UPDCharacterVoiceComponent>())
		{
			Voice->StopActionSound();
		}
	}
	bStartSoundPlaying = false;
	if (UPDAbilitySystemComponent* AbilitySystem = ActorInfo
		? Cast<UPDAbilitySystemComponent>(ActorInfo->AbilitySystemComponent.Get())
		: nullptr)
	{
		AbilitySystem->EndTimedActionState(TimedStateHandle);
	}
	TimedStateHandle.Invalidate();

	Super::EndAbility(
		Handle,
		ActorInfo,
		ActivationInfo,
		bReplicateEndAbility,
		bWasCancelled);
}

bool UPDGA_TimedAction::CanBeCanceled() const
{
	return !IsFinishingAction() && Super::CanBeCanceled();
}

bool UPDGA_TimedAction::TryBeginExecutionWindow()
{
	return !IsFinishingAction();
}

void UPDGA_TimedAction::HandleCheckInterval()
{
	if (!IsActive() || IsFinishingAction())
	{
		return;
	}

	FString Reason;
	if (!CanContinue(Reason))
	{
		Interrupt(Reason);
	}
}

void UPDGA_TimedAction::HandleDurationElapsed()
{
	if (!IsActive() || IsFinishingAction())
	{
		return;
	}

	StopTimers();
	FString Reason;
	if (!CanContinue(Reason))
	{
		Interrupt(Reason);
		return;
	}

	// 대상에게 결과를 준 뒤 사용자 쪽 완료(소모)를 실행한다. 마지막 아이템을 쓰는 소모가
	// 손을 비우며 이 Ability를 회수할 수 있으므로 결과가 먼저다.
	const UPDAbilityDefinition* Definition = GetActiveDefinition();
	const bool bHasExecuteHook = Definition && Definition->FindActionHook(TAG_PD_ActionHook_OnExecute);
	if (!ExecutePulse() && bHasExecuteHook)
	{
		Interrupt(TEXT("대상에게 결과를 주지 못했습니다."));
		return;
	}
	if (!IsFinishingAction())
	{
		FinishAction(false, true);
	}
}

bool UPDGA_TimedAction::CanContinue(FString& OutReason) const
{
	OutReason.Reset();
	const UPDTimedActionDefinition* Definition =
		Cast<UPDTimedActionDefinition>(GetActiveDefinition());
	const UPDInstantActionTargeting* Targeting = Definition
		? Cast<UPDInstantActionTargeting>(Definition->ActionTargeting)
		: nullptr;
	AActor* Avatar = GetAvatarActorFromActorInfo();
	UAbilitySystemComponent* SourceAbilitySystem = GetAbilitySystemComponentFromActorInfo();
	if (!Definition || !Targeting || !Avatar || !SourceAbilitySystem)
	{
		OutReason = TEXT("Definition, Targeting, Avatar 중 하나가 없습니다.");
		return false;
	}

	if (SourceAbilitySystem->HasMatchingGameplayTag(TAG_PD_State_HandsBlocked))
	{
		OutReason = TEXT("손을 쓸 수 없는 상태입니다.");
		return false;
	}

	if (!IsSourceOnGround())
	{
		OutReason = TEXT("사용자가 땅에서 떨어졌습니다.");
		return false;
	}

	const FPDActionTargetingContext TargetingContext = BuildTargetingContext();
	if (bHasActivationTarget &&
		(!IsValid(TargetingContext.ActivationTarget) ||
			!Targeting->IsActivationTargetInRange(*Avatar, *TargetingContext.ActivationTarget)))
	{
		OutReason = TEXT("대상이 없거나 거리 밖입니다.");
		return false;
	}

	FPDActionTargetingResult Result;
	Targeting->GatherTargets(TargetingContext, Result);
	if (Result.Targets.IsEmpty())
	{
		OutReason = TEXT("대상이 없습니다.");
		return false;
	}

	for (const FPDActionTarget& Target : Result.Targets)
	{
		if (!PassesRequiredFragments(
			TAG_PD_ActionHook_OnExecute,
			UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(Target.Actor),
			Target.Actor,
			OutReason))
		{
			return false;
		}
	}

	return PassesRequiredFragments(
		TAG_PD_ActionHook_OnComplete,
		SourceAbilitySystem,
		Avatar,
		OutReason);
}

bool UPDGA_TimedAction::IsSourceOnGround() const
{
	const ACharacter* Character = Cast<ACharacter>(GetAvatarActorFromActorInfo());
	const UCharacterMovementComponent* Movement = Character
		? Character->GetCharacterMovement()
		: nullptr;
	return !Movement || Movement->IsMovingOnGround();
}

bool UPDGA_TimedAction::PassesRequiredFragments(
	FGameplayTag HookTag,
	UAbilitySystemComponent* TargetAbilitySystem,
	AActor* TargetActor,
	FString& OutReason) const
{
	const UPDAbilityDefinition* Definition = GetActiveDefinition();
	const FPDActionHookStruct* Hook = Definition ? Definition->FindActionHook(HookTag) : nullptr;
	if (!Hook)
	{
		return true;
	}

	const FPDActionExecutionContext Context =
		MakeHookContext(TargetAbilitySystem, TargetActor, nullptr, nullptr);
	for (const UPDActionFragment* Fragment : Hook->Fragments)
	{
		if (!IsValid(Fragment) || !Fragment->bRequired || !Context.AllowsFragment(*Fragment))
		{
			continue;
		}

		FString FragmentError;
		if (!Fragment->CanExecute(Context, FragmentError))
		{
			OutReason = FString::Printf(
				TEXT("'%s'의 조건이 맞지 않습니다: %s"),
				*GetNameSafe(Fragment),
				*FragmentError);
			return false;
		}
	}

	return true;
}

void UPDGA_TimedAction::BeginTargetProgress(const UPDTimedActionDefinition& Definition, float Duration)
{
	const auto* Targeting = Cast<UPDInstantActionTargeting>(Definition.ActionTargeting);
	if (!Targeting) return;
	const auto* Hook = Definition.FindActionHook(TAG_PD_ActionHook_OnExecute);
	const bool bHealing = Hook && Hook->Fragments.ContainsByPredicate([](const auto& Fragment) { return Fragment && Fragment->IsA<UPDRestoreHealthFragment>(); });
	FPDActionTargetingResult Targets;
	Targeting->GatherTargets(BuildTargetingContext(), Targets);
	for (const auto& Target : Targets.Targets)
	{
		auto* Receiver = Cast<UPDAbilitySystemComponent>(UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(Target.Actor));
		if (!Receiver || TargetProgress.Contains(Receiver)) continue;
		const auto Id = Receiver->BeginReceivedTimedAction(GetAvatarActorFromActorInfo(), Duration, bHealing);
		if (Id.IsValid()) TargetProgress.Add(Receiver, Id);
	}
}

void UPDGA_TimedAction::EndTargetProgress()
{
	for (const auto& Pair : TargetProgress)
		if (auto* Receiver = Pair.Key.Get()) Receiver->EndReceivedTimedAction(Pair.Value);
	TargetProgress.Reset();
}

void UPDGA_TimedAction::PlayStartSound()
{
	const UPDTimedActionDefinition* Definition =
		Cast<UPDTimedActionDefinition>(GetActiveDefinition());
	const AActor* Avatar = GetAvatarActorFromActorInfo();
	if (!IsActive() || !Definition || !Definition->StartSound || !Avatar)
	{
		return;
	}

	// 서버 전용 행동이라 사용자 몸의 목소리 컴포넌트가 모든 화면에 전한다.
	if (UPDCharacterVoiceComponent* Voice = Avatar->FindComponentByClass<UPDCharacterVoiceComponent>())
	{
		Voice->PlayActionSound(Definition->StartSound);
		bStartSoundPlaying = true;
	}
}

UAnimMontage* UPDGA_TimedAction::ResolveUseMontage(const UPDTimedActionDefinition& Definition) const
{
	return bTargetsOther && IsValid(Definition.OtherTargetMontage)
		? Definition.OtherTargetMontage.Get()
		: Definition.ActionMontage.Montage.Get();
}

bool UPDGA_TimedAction::IsFullBodyMontage(const UAnimMontage* Montage)
{
	if (!IsValid(Montage))
	{
		return false;
	}
	for (const FSlotAnimationTrack& Track : Montage->SlotAnimTracks)
	{
		if (Track.SlotName.ToString().Contains(TEXT("FullBody")))
		{
			return true;
		}
	}
	return false;
}

void UPDGA_TimedAction::BeginUseMontage(const UPDTimedActionDefinition& Definition, float Duration)
{
	UAnimMontage* Montage = ResolveUseMontage(Definition);
	const bool bFullBody = IsFullBodyMontage(Montage);
	ATPSCharacterBase* Character = Cast<ATPSCharacterBase>(GetAvatarActorFromActorInfo());
	if (!IsValid(Montage) || !Character || Montage->RateScale <= 0.0f || Duration <= 0.0f)
	{
		return;
	}

	// 몽타주가 사용 시간 동안 딱 한 번 재생되게 재생률을 맞춘다. 회복 시간 연구로 시간이 줄면
	// 동작도 같이 빨라져 완료 순간과 동작 끝이 맞는다. ActionMontage.PlayRate는 쓰지 않는다.
	const float PlayRate = Montage->GetPlayLength() / (Montage->RateScale * Duration);
	UseMontageToken = Character->PlayAnimationMontage(TEXT("TimedAction"), Montage, PlayRate, bFullBody);
	if (UseMontageToken == 0)
	{
		UE_LOG(LogPDTimedAction, Warning, TEXT("'%s'의 사용 동작 몽타주 '%s'를 틀지 못했습니다."),
			*GetNameSafe(Character), *GetNameSafe(Montage));
	}
}

void UPDGA_TimedAction::EndUseMontage(bool bInterrupted)
{
	const int32 Token = UseMontageToken;
	UseMontageToken = 0;
	if (Token == 0 || !bInterrupted)
	{
		return;
	}

	if (ATPSCharacterBase* Character = Cast<ATPSCharacterBase>(GetAvatarActorFromActorInfo()))
	{
		Character->CancelAnimationAction(Token);
	}
}

void UPDGA_TimedAction::StopTimers()
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(CheckTimerHandle);
		World->GetTimerManager().ClearTimer(DurationTimerHandle);
		World->GetTimerManager().ClearTimer(StartSoundTimerHandle);
	}
	CheckTimerHandle.Invalidate();
	DurationTimerHandle.Invalidate();
	StartSoundTimerHandle.Invalidate();
}

void UPDGA_TimedAction::Interrupt(const FString& Reason)
{
	UE_LOG(
		LogPDTimedAction,
		Log,
		TEXT("'%s'의 시간 행동을 끝냅니다: %s"),
		*GetNameSafe(GetAvatarActorFromActorInfo()),
		*Reason);
	FinishAction(true, false);
}
