#include "PDDrone.h"

#include "PDDroneAttackAbility.h"
#include "PDDroneController.h"
#include "PDDroneMovementComponent.h"
#include "Components/AudioComponent.h"
#include "Components/CapsuleComponent.h"
#include "GameFramework/CharacterMovementComponent.h"

APDDrone::APDDrone(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer.SetDefaultSubobjectClass<UPDDroneMovementComponent>(ACharacter::CharacterMovementComponentName))
{
	AttackAbilityClass = UPDDroneAttackAbility::StaticClass();
	AIControllerClass = APDDroneController::StaticClass();
	GetCapsuleComponent()->InitCapsuleSize(40.0f, 30.0f);
	EngineAudio = CreateDefaultSubobject<UAudioComponent>(TEXT("EngineAudio"));
	EngineAudio->SetupAttachment(GetCapsuleComponent());
	EngineAudio->bAutoActivate = false;
}

UPDDroneMovementComponent* APDDrone::GetDroneMovement() const
{
	return Cast<UPDDroneMovementComponent>(GetCharacterMovement());
}

void APDDrone::BeginPlay()
{
	Super::BeginPlay();
	HomeLocation = GetNavAgentLocation();
	// 소리는 화면이 있는 머신만 낸다. 리슨 서버 호스트도 여기서 재생한다.
	if (EngineSound && !IsNetMode(NM_DedicatedServer) && IsAlive())
	{
		EngineAudio->SetSound(EngineSound);
		if (EngineAttenuation) EngineAudio->AttenuationSettings = EngineAttenuation;
		EngineAudio->Play();
	}
}

void APDDrone::Tick(const float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!EngineAudio->IsPlaying()) return;
	const UCharacterMovementComponent* Movement = GetCharacterMovement();
	const float SpeedRatio = Movement && Movement->GetMaxSpeed() > 0.0f
		? FMath::Clamp(static_cast<float>(GetVelocity().Size()) / Movement->GetMaxSpeed(), 0.0f, 1.0f) : 0.0f;
	EngineAudio->SetPitchMultiplier(FMath::Lerp(EnginePitchRange.X, EnginePitchRange.Y, SpeedRatio));
}

void APDDrone::OnDeathPresented()
{
	EngineAudio->FadeOut(0.3f, 0.0f);
}
