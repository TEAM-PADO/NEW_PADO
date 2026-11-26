#include "PDOctoFX.h"

#include "PDOctoAttackTypes.h"
#include "PADO/Settings/PDGameUserSettings.h"
#include "Camera/CameraShakeBase.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/AudioComponent.h"
#include "Sound/SoundAttenuation.h"
#include "Sound/SoundBase.h"
#include "Sound/SoundClass.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/WorldSettings.h"
#include "Components/SceneComponent.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "Particles/ParticleSystem.h"
#include "Particles/ParticleSystemComponent.h"

namespace PDOctoFX
{
	void SpawnAtLocation(const UObject* WorldContext, UFXSystemAsset* System, const FVector& Location, const FRotator& Rotation, const float Scale)
	{
		const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
		if (!System || !World || World->GetNetMode() == NM_DedicatedServer) return;
		// 판정과 무관한 일회성 FX: 풀에서 가져와 끝나면 자동으로 돌려준다.
		if (UNiagaraSystem* Niagara = Cast<UNiagaraSystem>(System))
		{
			UNiagaraFunctionLibrary::SpawnSystemAtLocation(WorldContext, Niagara, Location, Rotation, FVector(Scale), true, true,
				ENCPoolMethod::AutoRelease, true);
		}
		else if (UParticleSystem* Cascade = Cast<UParticleSystem>(System))
		{
			UGameplayStatics::SpawnEmitterAtLocation(WorldContext, Cascade, Location, Rotation, FVector(Scale), true,
				EPSCPoolMethod::AutoRelease, true);
		}
	}

	UFXSystemComponent* SpawnAttached(UFXSystemAsset* System, USceneComponent* Parent, const FName Socket, const float Scale)
	{
		const UWorld* World = Parent ? Parent->GetWorld() : nullptr;
		if (!System || !World || World->GetNetMode() == NM_DedicatedServer) return nullptr;
		// 붙인 FX는 부모가 사라지면 함께 사라진다. 호출자가 끄면 남은 입자만 마저 재생하고 정리된다.
		if (UNiagaraSystem* Niagara = Cast<UNiagaraSystem>(System))
		{
			return UNiagaraFunctionLibrary::SpawnSystemAttached(Niagara, Parent, Socket, FVector::ZeroVector, FRotator::ZeroRotator,
				FVector(Scale), EAttachLocation::KeepRelativeOffset, true, ENCPoolMethod::None, true, true);
		}
		if (UParticleSystem* Cascade = Cast<UParticleSystem>(System))
		{
			return UGameplayStatics::SpawnEmitterAttached(Cascade, Parent, Socket, FVector::ZeroVector, FRotator::ZeroRotator,
				FVector(Scale), EAttachLocation::KeepRelativeOffset, true, EPSCPoolMethod::None, true);
		}
		return nullptr;
	}

	void PlayCameraShake(const UObject* WorldContext, const FPDOctoCameraShake& Shake, const FVector& Epicenter)
	{
		const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
		if (!Shake.Shake || Shake.Scale <= 0.0f || !World || World->GetNetMode() == NM_DedicatedServer) return;
		const UPDGameUserSettings* Settings = UPDGameUserSettings::Get();
		const float SettingScale = Settings ? Settings->GetCameraShakeScale() : 1.0f;
		if (SettingScale <= 0.0f) return;
		const float Inner = FMath::Max(Shake.InnerRadius, 0.0f);
		const float Outer = FMath::Max(Shake.OuterRadius, Inner + 1.0f);
		// 이 기기의 로컬 플레이어마다 카메라 위치와 중심 사이 거리로 줄인다(안쪽 원은 그대로, 바깥 원에서 0).
		for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
		{
			const APlayerController* Controller = It->Get();
			APlayerCameraManager* Camera = Controller && Controller->IsLocalController() ? Controller->PlayerCameraManager.Get() : nullptr;
			if (!Camera) continue;
			const float Distance = FVector::Dist(Camera->GetCameraLocation(), Epicenter);
			if (Distance >= Outer) continue;
			const float Falloff = Distance <= Inner ? 1.0f : 1.0f - (Distance - Inner) / (Outer - Inner);
			Camera->StartCameraShake(Shake.Shake, Shake.Scale * Falloff * SettingScale);
		}
	}

	void PlaySounds(const UObject* WorldContext, const TArray<FPDOctoSound>& Sounds, const FVector& Location,
		USoundAttenuation* Attenuation, USoundClass* SoundClass, USceneComponent* AttachTo)
	{
		UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
		if (Sounds.IsEmpty() || !World || World->GetNetMode() == NM_DedicatedServer || !World->bAllowAudioPlayback) return;
		// 소유 액터(컴포넌트면 그 주인). 없으면 월드 설정 액터에 붙인다.
		AActor* Owner = const_cast<AActor*>(Cast<AActor>(WorldContext));
		if (!Owner)
		{
			if (const UActorComponent* Component = Cast<UActorComponent>(WorldContext)) Owner = Component->GetOwner();
		}
		if (!Owner) Owner = World->GetWorldSettings();
		if (!Owner) return;
		for (const FPDOctoSound& Entry : Sounds)
		{
			if (!Entry.Sound || Entry.Volume <= 0.0f) continue;
			// 소리 에셋에 3D 감쇠·사운드 클래스가 없어도(예: 원본 팩 대사) 옥토 공통 값을 적용해 거리 감쇠·볼륨 설정을 따르게 한다.
			UAudioComponent* Audio = NewObject<UAudioComponent>(Owner);
			Audio->bAutoDestroy = true;
			Audio->bAllowSpatialization = true;
			if (Attenuation) Audio->AttenuationSettings = Attenuation;
			if (SoundClass) Audio->SoundClassOverride = SoundClass;
			Audio->SetSound(Entry.Sound);
			Audio->SetVolumeMultiplier(Entry.Volume);
			Audio->SetPitchMultiplier(Entry.Pitch);
			Audio->SetWorldLocation(Location);
			Audio->RegisterComponentWithWorld(World);
			if (AttachTo) Audio->AttachToComponent(AttachTo, FAttachmentTransformRules::KeepWorldTransform);
			Audio->Play();
		}
	}
}
