#include "PADO/AbilitySystem/Ability/PDGA_FireAction.h"

#include "AbilitySystemBlueprintLibrary.h"
#include "AbilitySystemComponent.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerState.h"
#include "GameplayAbilitySpec.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/SoundBase.h"
#include "PADO/AbilitySystem/Attribute/PDCombatAttributeSet.h"
#include "PADO/Character/PDCharacterBase.h"
#include "PADO/AbilitySystem/Component/PDAbilitySystemComponent.h"
#include "PADO/AbilitySystem/Definition/PDFireActionDefinition.h"
#include "PADO/AbilitySystem/Effect/PDExecCalc_Damage.h"
#include "PADO/AbilitySystem/Fragment/PDActionExecutionContext.h"
#include "PADO/AbilitySystem/Interface/PDAimStateProvider.h"
#include "PADO/AbilitySystem/Struct/PDActionHookStruct.h"
#include "PADO/AbilitySystem/Rules/PDCampRules.h"
#include "PADO/AbilitySystem/Rules/PDUserValueRules.h"
#include "PADO/AbilitySystem/Tag/PDAbilityGameplayTags.h"
#include "PADO/AbilitySystem/Targeting/PDActionTargeting.h"
#include "PADO/AbilitySystem/Task/PDAbilityTask_FireLoop.h"
#include "PADO/Item/Component/PDHeldItemComponent.h"
#include "PADO/Item/Component/PDWeaponMagazineComponent.h"
#include "PADO/Item/PDWorldItemActor.h"

DEFINE_LOG_CATEGORY_STATIC(LogPDFireAction, Log, All);

namespace PDFireAction
{
	FPDActionExecutionContext MakeTargetContext(
		const UPDAbilityDefinition& Definition,
		const FPDActionExecutionContext& BaseContext,
		const FPDFireShotTraceStruct& Trace,
		const FPDFireShotHitStruct& Hit)
	{
		FPDActionExecutionContext Context = BaseContext;
		Context.TargetActor = Hit.Actor.Get();
		Context.TargetAbilitySystem =
			UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(Context.TargetActor);
		if (Hit.bHasHitResult)
		{
			Context.HitResult = Hit.ToHitResult(Trace.TraceStart, Trace.ShotEnd);
			Context.bHasHitResult = true;
			const UPDFireActionDefinition* FireDefinition = Cast<UPDFireActionDefinition>(&Definition);
			// 머리인지는 맞은 몸의 골격이 정한다. 머리 판정이 없는 캐릭터는 목록이 비어 있다.
			if (FireDefinition && APDCharacterBase::IsHeadHit(Context.TargetActor, Context.HitResult))
			{
				// 대상마다 원래 탄약 배율에서 계산한다. 첫 명중 Hook도 같은 값을 쓴다.
				Context.DamageMultiplier *= FireDefinition->GetHeadshotDamageMultiplier();
				Context.bHeadHit = true;
			}
			if (Context.TargetAbilitySystem)
			{
				Context.bArmorBlocked = UPDExecCalc_Damage::GetArmorReductionSteps(
					*Context.TargetAbilitySystem, Context.bHeadHit, Context.ArmorPenetration) > 0;
			}
		}
		return Context;
	}

	/** 사수 자신을 대상으로 하는 문맥이다. 발 시작과 판정 선의 Hook이 쓴다. */
	FPDActionExecutionContext MakeSourceContext(
		const FPDActionExecutionContext& BaseContext,
		const FPDFireShotTraceStruct* Trace)
	{
		FPDActionExecutionContext Context = BaseContext;
		Context.TargetAbilitySystem = BaseContext.SourceAbilitySystem;
		Context.TargetActor = BaseContext.SourceActor;
		if (Trace && Trace->bHasShotResult)
		{
			Context.ShotResult = Trace->MakeShotResult();
			Context.bHasShotResult = true;
		}
		return Context;
	}

	/**
	 * 이 발에서 실행할 판정 선 수다. Definition의 산탄 수보다 많이 온 선은 버린다.
	 * 쏜 머신이 판정하는 구조라, 잘못 만들어진 기록이 피해를 부풀리지 않게 하는 상한이다.
	 */
	int32 GetExecutedTraceCount(
		const UPDAbilityDefinition& Definition,
		const FPDFireShotStruct& Shot)
	{
		const UPDFireActionDefinition* FireDefinition = Cast<UPDFireActionDefinition>(&Definition);
		const int32 PelletsPerShot = FireDefinition ? FMath::Max(1, FireDefinition->PelletsPerShot) : 1;
		return FMath::Min(Shot.Traces.Num(), PelletsPerShot);
	}

	/** 판정 선 하나의 대상 Hook을 실행한다. 첫 명중은 그 선에서 처음 맞은 대상이다. */
	void ExecuteTraceTargetHooks(
		const UPDAbilityDefinition& Definition,
		const FPDActionExecutionContext& BaseContext,
		const FPDFireShotTraceStruct& Trace,
		const FPDActionHookStruct* ExecuteHook,
		const FPDActionHookStruct* FirstHitHook)
	{
		const FPDFireShotHitStruct* FirstHit = nullptr;
		for (const FPDFireShotHitStruct& Hit : Trace.Hits)
		{
			// 그사이 사라진 대상은 그 대상만 건너뛴다.
			if (!IsValid(Hit.Actor.Get()))
			{
				continue;
			}

			if (Hit.bHasHitResult && !FirstHit)
			{
				FirstHit = &Hit;
			}

			if (ExecuteHook)
			{
				UPDGA_Base::ExecuteHookFragments(
					TAG_PD_ActionHook_OnExecute,
					*ExecuteHook,
					MakeTargetContext(Definition, BaseContext, Trace, Hit));
			}
		}

		if (FirstHitHook && FirstHit)
		{
			UPDGA_Base::ExecuteHookFragments(
				TAG_PD_ActionHook_OnFirstHit,
				*FirstHitHook,
				MakeTargetContext(Definition, BaseContext, Trace, *FirstHit));
		}
	}

	/**
	 * 아이템 사용 몽타주를 이 머신에서 한 발만큼 재생한다. 쏜 머신은 쏜 순간, 관찰자는
	 * 발 묶음을 받았을 때 PresentShot이 부르므로 따로 복제하지 않는다. 재장전 몽타주처럼
	 * 든 사람의 애니메이션 메시에서 재생한다.
	 */
	void PlayShotMontage(AActor* Shooter, const FPDActionMontageConfigStruct& MontageConfig)
	{
		const ACharacter* Character = Cast<ACharacter>(Shooter);
		const USkeletalMeshComponent* Mesh = Character ? Character->GetMesh() : nullptr;
		UAnimInstance* AnimInstance = Mesh ? Mesh->GetAnimInstance() : nullptr;
		if (!AnimInstance || !IsValid(MontageConfig.Montage))
		{
			return;
		}

		if (AnimInstance->Montage_Play(MontageConfig.Montage, MontageConfig.PlayRate) > 0.0f &&
			!MontageConfig.StartSection.IsNone())
		{
			AnimInstance->Montage_JumpToSection(MontageConfig.StartSection, MontageConfig.Montage);
		}
	}

	/**
	 * 한 발의 Hook을 순서대로 실행한다. 쏜 머신의 연출, 서버의 결과, 관찰자의
	 * 연출이 모두 이 순서를 지난다. 어떤 Fragment를 돌릴지는 문맥의 실행 범위가
	 * 정한다.
	 *
	 * OnExecuteStart는 발마다 한 번이다(탄약 소비, 발사 연출, 소음). 필수 Fragment가
	 * 실패하면 나머지를 실행하지 않고 false를 돌려준다. 그 뒤 판정 선마다 OnTrace를
	 * 실행하고, 명중을 인정하면 그 선의 대상마다 OnExecute, 첫 명중에 OnFirstHit을
	 * 실행한다. 산탄 피해와 방어 계산은 그래서 산탄마다 따로다.
	 */
	bool ExecuteShotHooks(
		const UPDAbilityDefinition& Definition,
		const FPDActionExecutionContext& BaseContext,
		const FPDFireShotStruct& Shot,
		bool bExecuteTargetHooks)
	{
		const int32 TraceCount = GetExecutedTraceCount(Definition, Shot);
		if (const FPDActionHookStruct* StartHook =
			Definition.FindActionHook(TAG_PD_ActionHook_OnExecuteStart))
		{
			// 이번 발 결과는 판정 선이 하나일 때만 정해진다. 산탄은 OnTrace가 선마다 받는다.
			const FPDFireShotTraceStruct* OnlyTrace = TraceCount == 1 ? &Shot.Traces[0] : nullptr;
			if (!UPDGA_Base::ExecuteHookFragments(
				TAG_PD_ActionHook_OnExecuteStart,
				*StartHook,
				MakeSourceContext(BaseContext, OnlyTrace)))
			{
				return false;
			}
		}

		const FPDActionHookStruct* TraceHook =
			Definition.FindActionHook(TAG_PD_ActionHook_OnTrace);
		const FPDActionHookStruct* ExecuteHook =
			Definition.FindActionHook(TAG_PD_ActionHook_OnExecute);
		const FPDActionHookStruct* FirstHitHook =
			Definition.FindActionHook(TAG_PD_ActionHook_OnFirstHit);
		for (int32 TraceIndex = 0; TraceIndex < TraceCount; ++TraceIndex)
		{
			const FPDFireShotTraceStruct& Trace = Shot.Traces[TraceIndex];

			// 판정 선은 명중이 아니라 쏜 사실이다. 지연 한계를 넘어도 실행한다.
			if (TraceHook)
			{
				UPDGA_Base::ExecuteHookFragments(
					TAG_PD_ActionHook_OnTrace,
					*TraceHook,
					MakeSourceContext(BaseContext, &Trace));
			}

			if (bExecuteTargetHooks)
			{
				ExecuteTraceTargetHooks(Definition, BaseContext, Trace, ExecuteHook, FirstHitHook);
			}
		}

		return true;
	}
}

UPDGA_FireAction::UPDGA_FireAction()
{
	// 무기 보유를 확정하는 쪽이 서버라서 활성화도 서버가 시작한다. 소유 클라이언트는
	// GAS가 따라 활성화시킨다. 발사는 활성화가 아니므로 이 왕복은 줍는 순간뿐이다.
	NetExecutionPolicy = EGameplayAbilityNetExecutionPolicy::ServerInitiated;

	// 서버 인스턴스는 서버만 끝낸다. 소유 클라이언트의 인스턴스가 먼저 끝났다고
	// 따라 끝내면, 다시 활성화할 주체가 없어 무기를 다시 들기 전까지 쏠 수 없다.
	bServerRespectsRemoteAbilityCancellation = false;

	// 무기를 드는 순간과 놓는 순간은 발사와 무관하다. 발 단위 Hook만 받는다.
	ResetActionHookContract();
	AddSupportedActionHook(TAG_PD_ActionHook_OnExecuteStart);
	AddSupportedActionHook(TAG_PD_ActionHook_OnTrace);
	AddSupportedActionHook(TAG_PD_ActionHook_OnExecute);
	AddSupportedActionHook(TAG_PD_ActionHook_OnFirstHit);
}

bool UPDGA_FireAction::UsesLocalTriggerInput() const
{
	return true;
}

void UPDGA_FireAction::OnGiveAbility(
	const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilitySpec& Spec)
{
	Super::OnGiveAbility(ActorInfo, Spec);

	UAbilitySystemComponent* AbilitySystem = ActorInfo
		? ActorInfo->AbilitySystemComponent.Get()
		: nullptr;
	if (!AbilitySystem || !ActorInfo->IsNetAuthority() || Spec.IsActive())
	{
		return;
	}

	// 무기를 든 순간부터 놓을 때까지 활성이다.
	if (!AbilitySystem->TryActivateAbility(Spec.Handle))
	{
		UE_LOG(
			LogPDFireAction,
			Warning,
			TEXT("Fire Action을 활성화하지 못해 이 무기로 쏠 수 없습니다. Source='%s'"),
			*GetNameSafe(Spec.SourceObject.Get()));
	}
}

bool UPDGA_FireAction::DoesAbilitySatisfyTagRequirements(
	const UAbilitySystemComponent& AbilitySystemComponent,
	const FGameplayTagContainer* SourceTags,
	const FGameplayTagContainer* TargetTags,
	FGameplayTagContainer* OptionalRelevantTags) const
{
	return true;
}

bool UPDGA_FireAction::CheckCooldown(
	const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo,
	FGameplayTagContainer* OptionalRelevantTags) const
{
	return true;
}

void UPDGA_FireAction::ApplyCooldown(
	const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo) const
{
}

void UPDGA_FireAction::ActivateAbility(
	const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo,
	const FGameplayEventData* TriggerEventData)
{
	FireLoop = nullptr;
	ResetShotBatches();
	ShooterHeldItems = nullptr;
	SourceMagazine = nullptr;

	// 다른 Ability의 Cancel로 끝나면 다시 활성화할 주체가 없어, 무기를 다시 들기
	// 전까지 쏠 수 없다. 발사를 막아야 하는 상태는 Block 태그로 발마다 본다.
	// Revoke와 Actor 종료는 EndAbility를 직접 부르므로 이 설정과 무관하게 끝난다.
	SetCanBeCanceled(false);

	// 소유 클라이언트에는 Spec과 활성화 알림이 무기 Actor보다 먼저 도착할 수 있다.
	// 여기서 끝내면 다시 활성화할 주체가 없으므로, 활성 상태는 두고 본문만 미룬다.
	// Source가 도착하면 OnSourceObjectArrived가 이 함수를 다시 부른다.
	bAwaitingSourceObject = IsSourceObjectPending(Handle, ActorInfo);
	if (bAwaitingSourceObject)
	{
		UE_LOG(
			LogPDFireAction,
			Log,
			TEXT("무기 Actor가 아직 도착하지 않아 Fire Action 활성화를 미룹니다. Handle=%s"),
			*Handle.ToString());
		return;
	}

	Super::ActivateAbility(Handle, ActorInfo, ActivationInfo, TriggerEventData);
	if (!IsActive() || IsFinishingAction())
	{
		return;
	}

	const UPDFireActionDefinition* Definition =
		Cast<UPDFireActionDefinition>(GetActiveDefinition());
	if (!Definition || !ActorInfo)
	{
		FinishAction(true, false);
		return;
	}

	// 발마다 찾지 않도록 활성화할 때 한 번 찾아 둔다. Grant 중에는 바뀌지 않는다.
	if (const APDWorldItemActor* SourceItem = GetActiveSourceItem())
	{
		SourceMagazine = SourceItem->GetMagazineComponent();
	}
	if (const AActor* Avatar = ActorInfo->AvatarActor.Get())
	{
		ShooterHeldItems = Avatar->FindComponentByClass<UPDHeldItemComponent>();
	}

	// 방아쇠는 조종하는 머신만 해석한다. 서버의 원격 사수 인스턴스는 발 묶음만 받는다.
	if (!ActorInfo->IsLocallyControlled())
	{
		return;
	}

	if (UPDWeaponMagazineComponent* Magazine = SourceMagazine.Get())
	{
		Magazine->BeginLocalShotSession(Handle, LastShotIndex);
	}

	FireLoop = UPDAbilityTask_FireLoop::Create(this, *Definition);
	FireLoop->ReadyForActivation();
}

void UPDGA_FireAction::EndAbility(
	const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo,
	bool bReplicateEndAbility,
	bool bWasCancelled)
{
	// 한 발의 결과로 끝나는 경우가 있다. 이미 처리한 발은 관찰자에게 보내고 끝낸다.
	FlushShotBatch();
	ResetShotBatches();
	FireLoop = nullptr;
	bAwaitingSourceObject = false;

	if (UPDWeaponMagazineComponent* Magazine = SourceMagazine.Get())
	{
		Magazine->EndLocalShotSession(Handle);
	}
	ShooterHeldItems = nullptr;
	SourceMagazine = nullptr;

	Super::EndAbility(
		Handle,
		ActorInfo,
		ActivationInfo,
		bReplicateEndAbility,
		bWasCancelled);
}

void UPDGA_FireAction::InputPressed(
	const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo)
{
	Super::InputPressed(Handle, ActorInfo, ActivationInfo);

	// 도착 알림 없이 Source가 채워진 경우에도 방아쇠를 당길 때 활성화를 마친다.
	OnSourceObjectArrived();
	if (FireLoop)
	{
		FireLoop->PressTrigger();
	}
}

void UPDGA_FireAction::InputReleased(
	const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo)
{
	Super::InputReleased(Handle, ActorInfo, ActivationInfo);
	if (FireLoop)
	{
		FireLoop->ReleaseTrigger();
	}
}

void UPDGA_FireAction::OnSourceObjectArrived()
{
	if (!bAwaitingSourceObject || !IsActive())
	{
		return;
	}

	const FGameplayAbilitySpecHandle Handle = GetCurrentAbilitySpecHandle();
	const FGameplayAbilityActorInfo* ActorInfo = GetCurrentActorInfo();
	if (IsSourceObjectPending(Handle, ActorInfo))
	{
		return;
	}

	UE_LOG(
		LogPDFireAction,
		Log,
		TEXT("무기 Actor가 도착해 미뤄 둔 Fire Action 활성화를 진행합니다. Handle=%s"),
		*Handle.ToString());
	ActivateAbility(Handle, ActorInfo, GetCurrentActivationInfo(), nullptr);
}

bool UPDGA_FireAction::IsSourceObjectPending(
	const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo) const
{
	// 서버에서 Source가 없는 것은 기다릴 일이 아니라 잘못된 Grant다.
	if (!ActorInfo || ActorInfo->IsNetAuthority() ||
		!ActorInfo->AbilitySystemComponent.IsValid())
	{
		return false;
	}

	const FGameplayAbilitySpec* Spec =
		ActorInfo->AbilitySystemComponent->FindAbilitySpecFromHandle(Handle);
	return Spec && !Spec->SourceObject.IsValid();
}

bool UPDGA_FireAction::TryBeginExecutionWindow()
{
	return IsActive() && !IsFinishingAction();
}

bool UPDGA_FireAction::GatesActivationOnPredictedState() const
{
	// 활성화는 무기를 드는 것이다. 탄약은 발마다 본다.
	return false;
}

EPDFireShotOutcome UPDGA_FireAction::TryFireLocalShot()
{
	const EPDFireShotOutcome Gate = EvaluateShotGate();
	if (Gate != EPDFireShotOutcome::Fired)
	{
		// 성공한 발의 Hook에는 들어가지 않는다. 탄약·반동·발 기록도 만들지 않는다.
		const FGameplayAbilityActorInfo* ActorInfo = GetCurrentActorInfo();
		const UPDFireActionDefinition* FireDefinition = Cast<UPDFireActionDefinition>(GetActiveDefinition());
		if (Gate == EPDFireShotOutcome::EmptyMagazine && ActorInfo && ActorInfo->IsLocallyControlled() &&
			ActorInfo->PlayerController.IsValid() && FireDefinition && FireDefinition->EmptyFireSound)
		{
			UGameplayStatics::PlaySound2D(GetAvatarActorFromActorInfo(), FireDefinition->EmptyFireSound);
		}
		return Gate;
	}

	const UPDAbilityDefinition* Definition = GetActiveDefinition();
	const UPDInstantActionTargeting* Targeting =
		Cast<UPDInstantActionTargeting>(Definition->ActionTargeting);
	UAbilitySystemComponent* AbilitySystem =
		GetAbilitySystemComponentFromActorInfo();
	if (!Targeting || !AbilitySystem)
	{
		return EPDFireShotOutcome::Exhausted;
	}

	const UPDFireActionDefinition* FireDefinition = Cast<UPDFireActionDefinition>(Definition);
	const int32 PelletsPerShot = FireDefinition ? FMath::Max(1, FireDefinition->PelletsPerShot) : 1;
	const FPDActionTargetingContext TargetingContext = BuildTargetingContext();

	FPDFireShotStruct Shot;
	Shot.ShotIndex = ++LastShotIndex;
	if (const UPDWeaponMagazineComponent* LoadedMagazine = SourceMagazine.Get())
	{
		Shot.ArmorPenetration = LoadedMagazine->GetLoadedAmmoPenetration();
	}
	Shot.Traces.Reserve(PelletsPerShot);
	// 산탄마다 판정을 따로 한다. Targeting이 판정마다 퍼짐 방향을 새로 뽑는다.
	for (int32 Pellet = 0; Pellet < PelletsPerShot; ++Pellet)
	{
		FPDActionTargetingResult Result;
		Targeting->GatherTargets(TargetingContext, Result);

		FPDFireShotTraceStruct& Trace = Shot.Traces.AddDefaulted_GetRef();
		if (Result.bHasShotResult)
		{
			Trace.SetShotResult(Result.ShotResult);
		}
		for (const FPDActionTarget& Target : Result.Targets)
		{
			if (IsValid(Target.Actor))
			{
				Trace.Hits.Add(FPDFireShotHitStruct::Make(
					Target.Actor,
					Target.bHasHitResult ? &Target.HitResult : nullptr));
			}
		}
	}

	// 쏜 머신의 화면에는 서버를 기다리지 않고 바로 보여 준다.
	PresentShot(
		AbilitySystem,
		GetCurrentSourceObject(),
		*Definition,
		Shot,
		this);

	APDWorldItemActor* SourceItem = GetActiveSourceItem();
	UPDHeldItemComponent* HeldItems = ShooterHeldItems.Get();
	if (HeldItems && SourceItem)
	{
		HeldItems->NotifyLocalShotFired(SourceItem);
	}

	if (AbilitySystem->IsOwnerActorAuthoritative())
	{
		// 서버가 조종하는 사수(리슨 호스트, AI)는 보낼 곳이 없다. 바로 처리해야
		// 다음 발의 게이트가 이 발의 탄약 소비를 본다.
		if (ProcessShot(Shot, true))
		{
			PendingRelay.Shots.Add(MoveTemp(Shot));
		}
		return EPDFireShotOutcome::Fired;
	}

	// 서버가 처리할 때까지 이 발만큼 탄약을 빼고 보여 주고 판정한다. 비용을 면제받으면(캠프) 서버도 빼지 않는다.
	UPDWeaponMagazineComponent* Magazine = SourceMagazine.Get();
	if (Magazine && !PDCampRules::WaivesConsumption(GetAvatarActorFromActorInfo()))
	{
		Magazine->RecordLocalShot(GetCurrentAbilitySpecHandle(), Shot.ShotIndex);
	}
	PendingShots.Shots.Add(MoveTemp(Shot));
	return EPDFireShotOutcome::Fired;
}

void UPDGA_FireAction::FlushShotBatch()
{
	UPDAbilitySystemComponent* AbilitySystem =
		Cast<UPDAbilitySystemComponent>(GetAbilitySystemComponentFromActorInfo());
	if (!AbilitySystem)
	{
		ResetShotBatches();
		return;
	}

	if (!PendingShots.Shots.IsEmpty())
	{
		PendingShots.AbilityHandle = GetCurrentAbilitySpecHandle();
		PendingShots.SourceObject = GetCurrentSourceObject();
		AbilitySystem->ServerSubmitFireShots(PendingShots);
		PendingShots.Shots.Reset();
	}

	if (!PendingRelay.Shots.IsEmpty())
	{
		PendingRelay.AbilityHandle = GetCurrentAbilitySpecHandle();
		PendingRelay.SourceObject = GetCurrentSourceObject();
		AbilitySystem->MulticastFireShots(PendingRelay);
		PendingRelay.Shots.Reset();
	}
}

void UPDGA_FireAction::ProcessShotBatch(const FPDFireShotBatchStruct& Batch)
{
	UAbilitySystemComponent* AbilitySystem =
		GetAbilitySystemComponentFromActorInfo();

	// 무기를 놓은 뒤 도착한 묶음은 버린다. 서버가 확정한 보유 상태가 우선이다.
	if (!AbilitySystem || !AbilitySystem->IsOwnerActorAuthoritative() ||
		!IsActive() || IsFinishingAction() ||
		Batch.AbilityHandle != GetCurrentAbilitySpecHandle() ||
		Batch.SourceObject.Get() != GetCurrentSourceObject())
	{
		return;
	}

	// 판단하려는 것은 순간이 아니라 환경이다. 서버가 잰 평균 핑을 쓴다.
	const bool bAcceptHits =
		ResolveShooterPingMilliseconds() <= MaxAcceptedPingMilliseconds;
	UPDWeaponMagazineComponent* Magazine = SourceMagazine.Get();
	for (const FPDFireShotStruct& Shot : Batch.Shots)
	{
		// 앞 발의 결과로 무기를 놓았으면 남은 발은 쏠 수 없었던 것이다.
		if (!IsActive() || IsFinishingAction())
		{
			break;
		}

		// 관찰자는 장전 탄종을 복제받지 않는다. 이 발이 탄창을 바꾸기 전의 서버 값을 실어 보낸다.
		const int32 ServerPenetration = Magazine ? Magazine->GetLoadedAmmoPenetration() : 0;
		if (ProcessShot(Shot, bAcceptHits))
		{
			PendingRelay.Shots.Add_GetRef(Shot).ArmorPenetration = ServerPenetration;
		}

		// 무효가 된 발도 처리한 발로 기록한다. 탄약은 줄지 않았으므로 소유
		// 클라이언트의 예측이 서버 값으로 수렴한다.
		if (Magazine)
		{
			Magazine->RecordProcessedShot(GetCurrentAbilitySpecHandle(), Shot.ShotIndex);
		}
	}

	FlushShotBatch();
}

void UPDGA_FireAction::PresentShotBatch(
	UAbilitySystemComponent* ShooterAbilitySystem,
	const FPDFireShotBatchStruct& Batch)
{
	UObject* SourceObject = Batch.SourceObject.Get();
	const UPDAbilityDefinition* Definition = nullptr;
	if (!ShooterAbilitySystem || !IsValid(SourceObject) ||
		!UPDAbilitySystemComponent::GetDefinitionFromSource(SourceObject, Definition) ||
		!Definition->IsA<UPDFireActionDefinition>())
	{
		// 무기나 Definition이 아직 복제되지 않았다. 연출만 빠지고 결과는 같다.
		return;
	}

	for (const FPDFireShotStruct& Shot : Batch.Shots)
	{
		PresentShot(ShooterAbilitySystem, SourceObject, *Definition, Shot, nullptr);
	}
}

EPDFireShotOutcome UPDGA_FireAction::EvaluateShotGate() const
{
	const FGameplayAbilityActorInfo* ActorInfo = GetCurrentActorInfo();
	UAbilitySystemComponent* AbilitySystem =
		GetAbilitySystemComponentFromActorInfo();
	const UPDAbilityDefinition* Definition = GetActiveDefinition();
	if (!IsActive() || IsFinishingAction() || !ActorInfo || !AbilitySystem ||
		!Definition || !IsValid(GetCurrentSourceObject()))
	{
		return EPDFireShotOutcome::Exhausted;
	}

	// 무기를 놓았거나 바꿨으면 이 활성화로는 더 쏠 수 없다.
	if (const APDWorldItemActor* SourceItem = GetActiveSourceItem())
	{
		if (!SourceItem->IsUsable() ||
			SourceItem->GetItemState() != EPDWorldItemState::Held ||
			SourceItem->GetHolder() != ActorInfo->AvatarActor.Get())
		{
			return EPDFireShotOutcome::Exhausted;
		}
	}

	// 막힌 동안은 쏘지 않되 방아쇠 상태는 유지한다.
	if (AbilitySystem->AreAbilityTagsBlocked(GetAssetTags()))
	{
		return EPDFireShotOutcome::Blocked;
	}

	// 꺼내는 동안도 막힘이다. 누르고 있던 자동 사격은 꺼내기가 끝나는 순간 이어진다.
	if (const UPDHeldItemComponent* HeldItems = ShooterHeldItems.Get();
		HeldItems && !HeldItems->IsReadyToUse(GetActiveSourceItem()))
	{
		return EPDFireShotOutcome::Blocked;
	}

	// Query at the shot, not after an animation transition or the next character tick.
	// A blocked trigger produces neither ammunition consumption nor recoil/cues.
	if (UPDHeldItemComponent* HeldItems = ShooterHeldItems.Get();
		HeldItems && HeldItems->IsFireObstructed())
	{
		return EPDFireShotOutcome::Blocked;
	}

	// 총은 견착·조준 상태에서만 쏜다. 평상시는 막힌 것으로 다루므로, 누르고 있던 자동
	// 사격은 견착하는 순간 이어지고 견착을 풀면 멈춘다. 조준 단계가 없는 사수(AI)는 그대로 쏜다.
	if (const IPDAimStateProvider* AimProvider =
		Cast<IPDAimStateProvider>(ActorInfo->AvatarActor.Get()))
	{
		if (AimProvider->GetAimState() == EPDAimState::Idle)
		{
			return EPDFireShotOutcome::Blocked;
		}
	}

	// 탄약처럼 실행 비용이 남았는지다. 소유 클라이언트는 예측 탄약을 본다.
	if (!PassesPredictedStateGate(
		*Definition,
		GetCurrentAbilitySpecHandle(),
		ActorInfo))
	{
		const UPDWeaponMagazineComponent* Magazine = SourceMagazine.Get();
		if (Magazine && !Magazine->IsReloading() && !Magazine->IsReloadRequested() &&
			Magazine->GetCurrentMagazineAmmo() == 0 && Magazine->GetMagazineCapacity() > 0)
		{
			return EPDFireShotOutcome::EmptyMagazine;
		}
		return EPDFireShotOutcome::Exhausted;
	}

	return EPDFireShotOutcome::Fired;
}

bool UPDGA_FireAction::ProcessShot(
	const FPDFireShotStruct& Shot,
	bool bAcceptHits)
{
	UAbilitySystemComponent* AbilitySystem =
		GetAbilitySystemComponentFromActorInfo();
	const UPDAbilityDefinition* Definition = GetActiveDefinition();
	if (!AbilitySystem || !AbilitySystem->IsOwnerActorAuthoritative() ||
		!Definition || !IsActive() || IsFinishingAction())
	{
		return false;
	}

	// 서버만 아는 무력화(사망, 기절)는 서버가 우선이다. 예측 Ability의 활성과
	// 종료는 발 묶음과 같은 채널의 신뢰성 RPC라 쏜 머신이 본 순서대로 도착하므로,
	// 여기서 어긋나는 것은 서버만 아는 상태뿐이다.
	if (AbilitySystem->AreAbilityTagsBlocked(GetAssetTags()))
	{
		return false;
	}

	// 꺼내기가 끝나기 전에 쏜 발은 무효다. 발은 쏜 뒤에 도착하므로 정상 입력은 여기서 걸리지 않는다.
	if (const UPDHeldItemComponent* HeldItems = ShooterHeldItems.Get();
		HeldItems && !HeldItems->IsReadyToUse(GetActiveSourceItem()))
	{
		return false;
	}

	// 쏘면 소생·회복품 사용을 끝낸다. 조준한 채 시작한 경우도 여기서 걸린다(2026-12-07).
	if (APDCharacterBase* Shooter = Cast<APDCharacterBase>(GetAvatarActorFromActorInfo()))
	{
		Shooter->CancelTimedActionAbilities();
	}

	FPDActionExecutionContext BaseContext =
		MakeHookContext(AbilitySystem, GetAvatarActorFromActorInfo(), nullptr, nullptr);
	BaseContext.ExecutionScope = EPDActionExecutionScope::ResultsOnly;
	BaseContext.ShotIndex = Shot.ShotIndex;
	// 클라이언트의 발 기록에는 배율을 받지 않는다. 탄약 소비 전에 서버 장전 상태로 확정한다.
	if (const UPDWeaponMagazineComponent* Magazine = SourceMagazine.Get())
	{
		BaseContext.DamageMultiplier = Magazine->GetLoadedAmmoDamageMultiplier();
		BaseContext.ArmorPenetration = Magazine->GetLoadedAmmoPenetration();
	}
	// 쏜 사람의 총기 피해 배율(Value.GunDamageScale, 총 분류면 총기 피해 연구)을 방어 계산 전 원피해에 곱한다.
	BaseContext.DamageMultiplier *= UPDUserValueRules::Resolve(
		TAG_PD_Value_GunDamageScale, 1.0f, GetCurrentSourceObject(), AbilitySystem);

	// 받은 판정을 다시 추적하지 않는다. 지연 한계를 넘으면 명중만 인정하지 않는다.
	// 쏜 것 자체는 사실이므로 탄약 소비는 그대로 한다.
	return PDFireAction::ExecuteShotHooks(
		*Definition,
		BaseContext,
		Shot,
		bAcceptHits);
}

float UPDGA_FireAction::ResolveShooterPingMilliseconds() const
{
	const APawn* ShooterPawn = Cast<APawn>(GetAvatarActorFromActorInfo());
	const APlayerState* PlayerState = ShooterPawn
		? ShooterPawn->GetPlayerState()
		: nullptr;

	// PlayerState가 없는 사수(AI)와 서버 자신의 플레이어는 지연이 없다.
	return PlayerState ? PlayerState->GetPingInMilliseconds() : 0.0f;
}

void UPDGA_FireAction::PresentShot(
	UAbilitySystemComponent* ShooterAbilitySystem,
	UObject* SourceObject,
	const UPDAbilityDefinition& Definition,
	const FPDFireShotStruct& Shot,
	UPDGA_Base* Ability)
{
	const UWorld* World = ShooterAbilitySystem
		? ShooterAbilitySystem->GetWorld()
		: nullptr;

	// 데디케이티드 서버에는 보는 사람이 없다.
	if (!World || World->GetNetMode() == NM_DedicatedServer)
	{
		return;
	}

	FPDActionExecutionContext BaseContext;
	BaseContext.Ability = Ability;
	BaseContext.SourceAbilitySystem = ShooterAbilitySystem;
	BaseContext.SourceActor = ShooterAbilitySystem->GetAvatarActor();
	BaseContext.EffectSourceObject = SourceObject;
	BaseContext.ExecutionScope = EPDActionExecutionScope::PresentationOnly;
	BaseContext.ShotIndex = Shot.ShotIndex;
	BaseContext.ArmorPenetration = Shot.ArmorPenetration;

	PDFireAction::PlayShotMontage(BaseContext.SourceActor, Definition.ActionMontage);
	PDFireAction::ExecuteShotHooks(Definition, BaseContext, Shot, true);
}

void UPDGA_FireAction::ResetShotBatches()
{
	PendingShots = FPDFireShotBatchStruct();
	PendingRelay = FPDFireShotBatchStruct();
}
