// Copyright PADO. All Rights Reserved.
#include "UI/Combat/PDHitFeedbackSubsystem.h"

#include "AbilitySystemGlobals.h"
#include "AbilitySystem/Attribute/PDHealthAttributeSet.h"
#include "AbilitySystem/Component/PDAbilitySystemComponent.h"
#include "AbilitySystem/Tag/PDAbilityGameplayTags.h"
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

void APDHitFeedbackRelay::ClientShowConfirmedHit_Implementation(EPDHitMarkerKind Kind, float Damage, FVector_NetQuantize Location, bool bKilled, bool bExplosion)
{
	APlayerController* Controller = Cast<APlayerController>(GetOwner());
	ULocalPlayer* Player = Controller ? Controller->GetLocalPlayer() : nullptr;
	if (UPDUISubsystem* UI = Player ? Player->GetSubsystem<UPDUISubsystem>() : nullptr)
		UI->FindOrCreateViewModel<UPDRaidHUDViewModel>()->NotifyConfirmedHit(Kind, Damage, Location, bKilled, bExplosion);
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
	// 서버 피해 계산과 같은 판정이다. 사격이 머리 명중이면 피해 Spec에 Damage.Part.Head를 붙인다.
	FGameplayTagContainer AssetTags;
	Spec.GetAllAssetTags(AssetTags);
	return AssetTags.HasTagExact(TAG_PD_Damage_Part_Head);
}

EPDHitMarkerKind UPDHitFeedbackSubsystem::ClassifyHit(const FPDDamageEvent& Event)
{
	// 방어구에 막힌 명중은 머리를 맞혔어도 막힘이다. 막힘과 머리 여부는 모두 서버 피해 계산이 정한 값이다.
	// 머리는 맞은 캐릭터의 머리 뼈 목록이 정하므로 머리가 없는 대상은 막힘 아니면 관통이다.
	if (Event.WasBlockedByArmor()) return EPDHitMarkerKind::Blocked;
	return IsConfirmedHeadshot(Event.EffectSpec) ? EPDHitMarkerKind::Head : EPDHitMarkerKind::Penetrated;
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
		[this, WeakTarget](const FPDDamageEvent& Event)
		{
			if (!FMath::IsFinite(Event.Damage) || Event.Damage <= 0.f || Event.NewHealth >= Event.OldHealth) return;
			APlayerController* Controller = nullptr;
			if (auto* State = Cast<APlayerState>(Event.Instigator)) Controller = State->GetPlayerController();
			else if (auto* Pawn = Cast<APawn>(Event.Instigator)) Controller = Cast<APlayerController>(Pawn->GetController());
			else Controller = Cast<APlayerController>(Event.Instigator);
			if (APDHitFeedbackRelay* Relay = GetRelay(Controller))
			{
				const AActor* Target = WeakTarget.Get();
				// 샷건은 펠릿마다 피해가 따로 들어오므로 결과도 펠릿마다 하나다.
				Relay->ClientShowConfirmedHit(ClassifyHit(Event), Event.Damage,
					GetHitLocation(Event.EffectSpec, Target), Event.DepletedHealth(), Event.IsExplosion());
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
