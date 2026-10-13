// Copyright PADO. All Rights Reserved.
#include "UI/Combat/PDHitFeedbackSubsystem.h"

#include "AbilitySystemGlobals.h"
#include "AbilitySystem/Attribute/PDHealthAttributeSet.h"
#include "AbilitySystem/Component/PDAbilitySystemComponent.h"
#include "AbilitySystem/Definition/PDFireActionDefinition.h"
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

void APDHitFeedbackRelay::ClientShowConfirmedHit_Implementation(bool bHeadshot)
{
	APlayerController* Controller = Cast<APlayerController>(GetOwner());
	ULocalPlayer* Player = Controller ? Controller->GetLocalPlayer() : nullptr;
	if (UPDUISubsystem* UI = Player ? Player->GetSubsystem<UPDUISubsystem>() : nullptr)
		UI->FindOrCreateViewModel<UPDRaidHUDViewModel>()->NotifyConfirmedHit(bHeadshot);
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

void UPDHitFeedbackSubsystem::BindEnemy(AActor* Actor)
{
	UAbilitySystemComponent* ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Actor);
	const UPDHealthAttributeSet* Health = ASC ? ASC->GetSet<UPDHealthAttributeSet>() : nullptr;
	if (!Health || DamageBindings.Contains(Health)) return;
	DamageBindings.Add(Health, Health->OnDamaged.AddWeakLambda(this,
		[this](AActor* Instigator, AActor*, const FGameplayEffectSpec& Spec, float Damage, float OldHealth, float NewHealth)
		{
			if (!FMath::IsFinite(Damage) || Damage <= 0.f || NewHealth >= OldHealth) return;
			APlayerController* Controller = nullptr;
			if (auto* State = Cast<APlayerState>(Instigator)) Controller = State->GetPlayerController();
			else if (auto* Pawn = Cast<APawn>(Instigator)) Controller = Cast<APlayerController>(Pawn->GetController());
			else Controller = Cast<APlayerController>(Instigator);
			if (APDHitFeedbackRelay* Relay = GetRelay(Controller)) Relay->ClientShowConfirmedHit(IsConfirmedHeadshot(Spec));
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
