#include "PADO/Character/PDCharacterVoiceComponent.h"

#include "Components/AudioComponent.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "PADO/AbilitySystem/Attribute/PDHealthAttributeSet.h"
#include "PADO/AbilitySystem/Component/PDAbilitySystemComponent.h"
#include "PADO/Character/PDCharacterBase.h"
#include "PADO/Character/PDHealthComponent.h"
#include "Sound/SoundAttenuation.h"
#include "Sound/SoundBase.h"
#include "TimerManager.h"
#include "UObject/UObjectIterator.h"

namespace PDCharacterVoice
{
	// 클라이언트가 처음 받은 생명 상태(관련성 재진입 포함)를 방금 일어난 변화로 오인하지 않게 한다.
	constexpr float IgnoreLifeStateAfterBeginPlaySeconds = 0.5f;
	constexpr float BindRefreshSeconds = 1.0f;
}

UPDCharacterVoiceComponent::UPDCharacterVoiceComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(true);
}

void UPDCharacterVoiceComponent::BeginPlay()
{
	Super::BeginPlay();
	UWorld* World = GetWorld();
	BeginPlayTime = World ? World->GetTimeSeconds() : 0.0f;
	if (const APDCharacterBase* Character = Cast<APDCharacterBase>(GetOwner()))
	{
		if (UPDHealthComponent* Health = Character->GetHealthComponent())
		{
			Health->OnLifeStateChanged.AddDynamic(this, &ThisClass::HandleLifeStateChanged);
		}
	}
	if (GetOwner()->HasAuthority() && World)
	{
		RefreshDamageBinding();
		World->GetTimerManager().SetTimer(BindTimerHandle, this, &ThisClass::RefreshDamageBinding,
			PDCharacterVoice::BindRefreshSeconds, true);
	}
}

void UPDCharacterVoiceComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* World = GetWorld()) World->GetTimerManager().ClearTimer(BindTimerHandle);
	UnbindDamage();
	if (const APDCharacterBase* Character = Cast<APDCharacterBase>(GetOwner()))
	{
		if (UPDHealthComponent* Health = Character->GetHealthComponent())
		{
			Health->OnLifeStateChanged.RemoveDynamic(this, &ThisClass::HandleLifeStateChanged);
		}
	}
	Super::EndPlay(EndPlayReason);
}

void UPDCharacterVoiceComponent::RefreshDamageBinding()
{
	const APDCharacterBase* Character = Cast<APDCharacterBase>(GetOwner());
	const UPDAbilitySystemComponent* AbilitySystem = Character ? Character->GetPDAbilitySystemComponent() : nullptr;
	const UPDHealthAttributeSet* HealthSet = AbilitySystem ? AbilitySystem->GetSet<UPDHealthAttributeSet>() : nullptr;
	if (HealthSet == BoundHealthSet.Get() && (!HealthSet || DamagedHandle.IsValid())) return;
	UnbindDamage();
	if (!HealthSet) return;
	BoundHealthSet = HealthSet;
	DamagedHandle = HealthSet->OnDamaged.AddUObject(this, &ThisClass::HandleDamaged);
}

void UPDCharacterVoiceComponent::UnbindDamage()
{
	if (const UPDHealthAttributeSet* HealthSet = BoundHealthSet.Get())
	{
		HealthSet->OnDamaged.Remove(DamagedHandle);
	}
	BoundHealthSet.Reset();
	DamagedHandle.Reset();
}

void UPDCharacterVoiceComponent::HandleDamaged(const FPDDamageEvent& Event)
{
	// 같은 ASC를 쓰는 다른 몸(플레이어가 몸을 바꾼 직후)의 피해는 받지 않는다.
	const APDCharacterBase* Character = Cast<APDCharacterBase>(GetOwner());
	if (!Character || Character->GetPDAbilitySystemComponent() == nullptr
		|| Character->GetPDAbilitySystemComponent()->GetAvatarActor() != Character) return;
	// 치명타는 사망(또는 기절) 소리가 맡는다.
	if (Event.Damage <= 0.0f || Event.NewHealth <= 0.0f || !IsOwnerAlive() || PainSounds.IsEmpty()) return;
	const float Now = GetWorld()->GetTimeSeconds();
	if (Now < NextPainTime) return;
	NextPainTime = Now + PainCooldown;
	MulticastPlayPain(static_cast<uint8>(PickIndex(PainSounds)));
}

bool UPDCharacterVoiceComponent::PlaySpotted()
{
	UWorld* World = GetWorld();
	if (!World || !GetOwner()->HasAuthority() || SpottedSounds.IsEmpty() || !IsOwnerAlive()) return false;
	const float Now = World->GetTimeSeconds();
	if (Now < NextSpottedTime) return false;
	const FVector Location = GetOwner()->GetActorLocation();
	for (TObjectIterator<UPDCharacterVoiceComponent> It; It; ++It)
	{
		const UPDCharacterVoiceComponent* Other = *It;
		if (Other == this || Other->GetWorld() != World || Other->LastSpottedTime < 0.0f || !Other->GetOwner()) continue;
		if (Now - Other->LastSpottedTime < SpottedShareSeconds
			&& FVector::DistSquared(Other->GetOwner()->GetActorLocation(), Location) < FMath::Square(SpottedShareRadius))
		{
			return false;
		}
	}
	NextSpottedTime = Now + SpottedCooldown;
	LastSpottedTime = Now;
	MulticastPlaySpotted(static_cast<uint8>(PickIndex(SpottedSounds)));
	return true;
}

void UPDCharacterVoiceComponent::PlayActionSound(USoundBase* Sound)
{
	if (Sound && GetOwner()->HasAuthority()) MulticastPlayActionSound(Sound);
}

void UPDCharacterVoiceComponent::StopActionSound()
{
	if (GetOwner()->HasAuthority()) MulticastStopActionSound();
}

void UPDCharacterVoiceComponent::MulticastPlayActionSound_Implementation(USoundBase* Sound)
{
	if (ActionAudio) ActionAudio->Stop();
	ActionAudio = SpawnAttached(Sound);
}

void UPDCharacterVoiceComponent::MulticastStopActionSound_Implementation()
{
	if (ActionAudio) ActionAudio->FadeOut(0.15f, 0.0f);
	ActionAudio = nullptr;
}

void UPDCharacterVoiceComponent::MulticastPlayPain_Implementation(const uint8 Index)
{
	// 복제가 늦어 이미 쓰러진 뒤 도착한 신음은 내지 않는다.
	if (!IsOwnerAlive() || !PainSounds.IsValidIndex(Index)) return;
	PlayLocal(PainSounds[Index], true);
}

void UPDCharacterVoiceComponent::MulticastPlaySpotted_Implementation(const uint8 Index)
{
	if (!IsOwnerAlive() || !SpottedSounds.IsValidIndex(Index)) return;
	PlayLocal(SpottedSounds[Index], true);
}

void UPDCharacterVoiceComponent::HandleLifeStateChanged(const EPDLifeState PreviousState, const EPDLifeState NewState)
{
	const UWorld* World = GetWorld();
	if (!World || World->GetTimeSeconds() - BeginPlayTime < PDCharacterVoice::IgnoreLifeStateAfterBeginPlaySeconds) return;
	if (NewState == EPDLifeState::Dead)
	{
		if (const int32 Index = PickIndex(DeathSounds); Index != INDEX_NONE) PlayLocal(DeathSounds[Index], true);
		else if (VoiceAudio) VoiceAudio->Stop();
	}
	else if (NewState == EPDLifeState::Downed && PreviousState == EPDLifeState::Alive)
	{
		if (VoiceAudio) VoiceAudio->Stop();
		if (const int32 Index = PickIndex(DownedSounds); Index != INDEX_NONE) PlayLocal(DownedSounds[Index], false);
	}
	else if (NewState == EPDLifeState::Alive && PreviousState == EPDLifeState::Downed)
	{
		if (const int32 Index = PickIndex(RevivedSounds); Index != INDEX_NONE) PlayLocal(RevivedSounds[Index], false);
	}
}

void UPDCharacterVoiceComponent::PlayLocal(USoundBase* Sound, const bool bVoice)
{
	UAudioComponent* Audio = SpawnAttached(Sound);
	if (!bVoice || !Audio) return;
	if (VoiceAudio && VoiceAudio != Audio) VoiceAudio->Stop();
	VoiceAudio = Audio;
}

UAudioComponent* UPDCharacterVoiceComponent::SpawnAttached(USoundBase* Sound)
{
	AActor* Owner = GetOwner();
	if (!Sound || !Owner || GetNetMode() == NM_DedicatedServer) return nullptr;
	USoundAttenuation* UseAttenuation = Attenuation;
	if (!UseAttenuation)
	{
		if (!DefaultAttenuation)
		{
			DefaultAttenuation = NewObject<USoundAttenuation>(this);
			FSoundAttenuationSettings& Settings = DefaultAttenuation->Attenuation;
			Settings.bAttenuate = true;
			Settings.bSpatialize = true;
			Settings.DistanceAlgorithm = EAttenuationDistanceModel::Linear;
			Settings.AttenuationShape = EAttenuationShape::Sphere;
			Settings.AttenuationShapeExtents = FVector(FMath::Max(0.0f, InnerRadius), 0.0f, 0.0f);
			Settings.FalloffDistance = FMath::Max(1.0f, FalloffDistance);
		}
		UseAttenuation = DefaultAttenuation;
	}
	// 몸(캡슐)에 붙여 움직여도 따라가게 한다. 몸이 사라져도 끝까지 들린다.
	USceneComponent* Root = Owner->GetRootComponent();
	if (!Root) return nullptr;
	return UGameplayStatics::SpawnSoundAttached(Sound, Root, NAME_None, FVector(0.0f, 0.0f, 60.0f),
		EAttachLocation::KeepRelativeOffset, false, VolumeMultiplier, 1.0f, 0.0f, UseAttenuation);
}

bool UPDCharacterVoiceComponent::IsOwnerAlive() const
{
	const APDCharacterBase* Character = Cast<APDCharacterBase>(GetOwner());
	return Character && Character->IsAlive();
}

int32 UPDCharacterVoiceComponent::PickIndex(const TArray<TObjectPtr<USoundBase>>& Sounds)
{
	return Sounds.IsEmpty() ? INDEX_NONE : FMath::RandRange(0, Sounds.Num() - 1);
}
