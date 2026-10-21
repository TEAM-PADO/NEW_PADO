// Copyright PADO. All Rights Reserved.
#include "UI/Combat/PDHitFeedbackSubsystem.h"

#include "AbilitySystemGlobals.h"
#include "AbilitySystem/Attribute/PDHealthAttributeSet.h"
#include "AbilitySystem/Component/PDAbilitySystemComponent.h"
#include "AbilitySystem/Definition/PDFireActionDefinition.h"
#include "AI/Boss/PDBossCharacterBase.h"
#include "AI/PDAICharacterBase.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "GameplayEffect.h"
#include "TimerManager.h"
#include "UI/PDUISubsystem.h"
#include "UI/Raid/ViewModel/PDRaidHUDViewModel.h"

APDHitFeedbackRelay::APDHitFeedbackRelay()
{
	bReplicates = true;
	bOnlyRelevantToOwner = true;
	PrimaryActorTick.bCanEverTick = false;
}

void APDHitFeedbackRelay::ClientShowConfirmedHit_Implementation(EPDHitMarkerKind Kind, float Damage, FVector_NetQuantize Location)
{
	APlayerController* Controller = Cast<APlayerController>(GetOwner());
	ULocalPlayer* Player = Controller ? Controller->GetLocalPlayer() : nullptr;
	if (UPDUISubsystem* UI = Player ? Player->GetSubsystem<UPDUISubsystem>() : nullptr)
		UI->FindOrCreateViewModel<UPDRaidHUDViewModel>()->NotifyConfirmedHit(Kind, Damage, Location);
}

void UPDHitFeedbackSubsystem::OnWorldBeginPlay(UWorld& World)
{
	Super::OnWorldBeginPlay(World);
	if (!World.IsGameWorld() || World.GetNetMode() == NM_Client) return;
	SpawnHandle = World.AddOnActorSpawnedHandler(FOnActorSpawned::FDelegate::CreateUObject(this, &ThisClass::HandleActorSpawned));
	BindEnemies();
	// 초기화가 늦은 ASC와 새 참가자만 추가 연결한다. 이미 연결된 피해 이벤트는 중복 구독하지 않는다.
	World.GetTimerManager().SetTimer(BindTimer, this, &ThisClass::BindEnemies, .5f, true);
}

APDHitFeedbackRelay* UPDHitFeedbackSubsystem::GetRelay(APlayerController* Controller)
{
	if (!Controller || !Controller->HasAuthority()) return nullptr;
	auto& Relay = Relays.FindOrAdd(Controller);
	if (!Relay.IsValid())
	{
		FActorSpawnParameters Params;
		Params.Owner = Controller;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		Relay = GetWorld()->SpawnActor<APDHitFeedbackRelay>(Params);
	}
	return Relay.Get();
}

void UPDHitFeedbackSubsystem::BindEnemies()
{
	for (auto It = DamageBindings.CreateIterator(); It; ++It) if (!It.Key().IsValid()) It.RemoveCurrent();
	for (auto It = Relays.CreateIterator(); It; ++It)
	{
		if (!It.Key().IsValid())
		{
			if (It.Value().IsValid()) It.Value()->Destroy();
			It.RemoveCurrent();
		}
	}
	for (TActorIterator<APDAICharacterBase> It(GetWorld()); It; ++It) BindEnemy(*It);
	for (auto It = GetWorld()->GetPlayerControllerIterator(); It; ++It) GetRelay(It->Get());
}

void UPDHitFeedbackSubsystem::HandleActorSpawned(AActor* Actor)
{
	if (!Actor || !Actor->IsA<APDAICharacterBase>()) return;
	const TWeakObjectPtr<AActor> WeakActor(Actor);
	GetWorld()->GetTimerManager().SetTimerForNextTick(FTimerDelegate::CreateWeakLambda(this,
		[this, WeakActor] { if (WeakActor.IsValid()) BindEnemy(WeakActor.Get()); }));
}

bool UPDHitFeedbackSubsystem::IsConfirmedHeadshot(const FGameplayEffectSpec& Spec)
{
	const FGameplayEffectContextHandle& Context = Spec.GetEffectContext();
	const FHitResult* Hit = Context.GetHitResult();
	const UPDAbilityDefinition* Definition = nullptr;
	if (!Hit || !UPDAbilitySystemComponent::GetDefinitionFromSource(Context.GetSourceObject(), Definition)) return false;
	const UPDFireActionDefinition* Fire = Cast<UPDFireActionDefinition>(Definition);
	return Fire && !Hit->BoneName.IsNone() && Fire->HeadshotBones.Contains(Hit->BoneName);
}

EPDHitMarkerKind UPDHitFeedbackSubsystem::ClassifyHit(const FGameplayEffectSpec& Spec, const AActor* Target)
{
	// 보스는 머리 배율이 없어 유효 명중이면 항상 X다(10-19). 막힘 판정은 아직 전투 결과가 없어 만들지 않는다.
	if (Target && Target->IsA<APDBossCharacterBase>()) return EPDHitMarkerKind::Penetrated;
	return IsConfirmedHeadshot(Spec) ? EPDHitMarkerKind::Head : EPDHitMarkerKind::Penetrated;
}

FVector UPDHitFeedbackSubsystem::GetHitLocation(const FGameplayEffectSpec& Spec, const AActor* Target)
{
	const FHitResult* Hit = Spec.GetEffectContext().GetHitResult();
	if (Hit && Hit->bBlockingHit) return Hit->ImpactPoint;
	return Target ? Target->GetActorLocation() : FVector::ZeroVector;
}

void UPDHitFeedbackSubsystem::BindEnemy(AActor* Actor)
{
	UAbilitySystemComponent* ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Actor);
	const UPDHealthAttributeSet* Health = ASC ? ASC->GetSet<UPDHealthAttributeSet>() : nullptr;
	if (!Health || DamageBindings.Contains(Health)) return;
	const TWeakObjectPtr<AActor> WeakTarget(Actor);
	DamageBindings.Add(Health, Health->OnDamaged.AddWeakLambda(this,
		[this, WeakTarget](AActor* Instigator, AActor*, const FGameplayEffectSpec& Spec, float Damage, float OldHealth, float NewHealth)
		{
			if (!FMath::IsFinite(Damage) || Damage <= 0.f || NewHealth >= OldHealth) return;
			APlayerController* Controller = nullptr;
			if (auto* State = Cast<APlayerState>(Instigator)) Controller = State->GetPlayerController();
			else if (auto* Pawn = Cast<APawn>(Instigator)) Controller = Cast<APlayerController>(Pawn->GetController());
			else Controller = Cast<APlayerController>(Instigator);
			if (APDHitFeedbackRelay* Relay = GetRelay(Controller))
			{
				const AActor* Target = WeakTarget.Get();
				Relay->ClientShowConfirmedHit(ClassifyHit(Spec, Target), Damage, GetHitLocation(Spec, Target));
			}
		}));
}

void UPDHitFeedbackSubsystem::Deinitialize()
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(BindTimer);
		if (SpawnHandle.IsValid()) World->RemoveOnActorSpawnedHandler(SpawnHandle);
	}
	for (auto& Binding : DamageBindings)
		if (Binding.Key.IsValid()) Binding.Key->OnDamaged.Remove(Binding.Value);
	DamageBindings.Reset();
	for (auto& Relay : Relays) if (Relay.Value.IsValid()) Relay.Value->Destroy();
	Relays.Reset();
	Super::Deinitialize();
}
