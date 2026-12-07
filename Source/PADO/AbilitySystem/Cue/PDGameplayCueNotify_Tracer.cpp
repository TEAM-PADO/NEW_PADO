#include "PADO/AbilitySystem/Cue/PDGameplayCueNotify_Tracer.h"

#include "Components/MeshComponent.h"
#include "Engine/World.h"
#include "GameplayEffectTypes.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "PADO/Character/PDFirstPersonAimComponent.h"
#include "PADO/Item/PDWorldItemActor.h"
#include "TimerManager.h"
#include "TPSCharacterBase.h"
#include "Camera/PlayerCameraManager.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "PhysicalMaterials/PhysicalMaterial.h"
#include "Sound/SoundAttenuation.h"
#include "Sound/SoundBase.h"
#include "UObject/ConstructorHelpers.h"

namespace PDTracerCue
{
	// 트레이서 Niagara System이 받는 User 파라미터다. User. 접두사는 컴포넌트가 붙인다.
	const FName TracerEndParameter(TEXT("TracerEnd"));
	const FName TracerSpeedParameter(TEXT("TracerSpeed"));
	const FName TracerLengthParameter(TEXT("TracerLength"));

	void SpawnImpact(
		UWorld* World,
		UNiagaraSystem* ImpactSystem,
		const FVector& Location,
		const FRotator& Rotation)
	{
		if (World && ImpactSystem)
		{
			UNiagaraFunctionLibrary::SpawnSystemAtLocation(
				World,
				ImpactSystem,
				Location,
				Rotation,
				FVector::OneVector,
				/*bAutoDestroy=*/ true,
				/*bAutoActivate=*/ true,
				ENCPoolMethod::AutoRelease);
		}
	}

	// 탄착 소리가 이 화면의 청취자에게 닿기까지 걸리는 시간이다. 히트스캔이라 탄착이 총성과 거의 같은
	// 순간에 나서 두 소리가 겹친다. 실제처럼 거리만큼 늦게 들리게 한다. 아주 가까우면 늦추지 않고, 아주 멀어도
	// 이 이상 늦추지 않는다(멀면 감쇠로 이미 작다). 청취자는 이 화면의 로컬 플레이어다.
	constexpr float SpeedOfSound = 34300.0f;          // cm/s
	constexpr float NoSoundDelayDistance = 500.0f;    // cm
	constexpr float MaxSoundTravelDelay = 0.4f;       // s

	float GetSoundTravelDelay(const UWorld* World, const FVector& Location)
	{
		for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
		{
			const APlayerController* Controller = It->Get();
			if (!Controller || !Controller->IsLocalController())
			{
				continue;
			}
			FVector Listener;
			FVector Front;
			FVector Right;
			Controller->GetAudioListenerPosition(Listener, Front, Right);
			const float Distance = static_cast<float>(FVector::Dist(Listener, Location));
			return Distance <= NoSoundDelayDistance ? 0.0f : FMath::Min(Distance / SpeedOfSound, MaxSoundTravelDelay);
		}
		return 0.0f;
	}

	// 지연이 있으면 월드 타이머로 건다. 큐는 Static이라 자기 상태를 들고 있지 않으므로 값만 붙잡는다.
	void PlaySoundAfter(
		UWorld* World,
		USoundBase* Sound,
		const FVector& Location,
		const float Volume,
		const float Pitch,
		USoundAttenuation* Attenuation,
		const float Delay)
	{
		if (!World || !Sound)
		{
			return;
		}
		if (Delay <= UE_KINDA_SMALL_NUMBER)
		{
			UGameplayStatics::PlaySoundAtLocation(World, Sound, Location, FRotator::ZeroRotator, Volume, Pitch, 0.0f, Attenuation);
			return;
		}
		FTimerHandle SoundTimer;
		World->GetTimerManager().SetTimer(
			SoundTimer,
			FTimerDelegate::CreateWeakLambda(
				World,
				[WeakWorld = TWeakObjectPtr<UWorld>(World),
					WeakSound = TWeakObjectPtr<USoundBase>(Sound),
					WeakAttenuation = TWeakObjectPtr<USoundAttenuation>(Attenuation),
					Location,
					Volume,
					Pitch]()
				{
					if (WeakWorld.IsValid() && WeakSound.IsValid())
					{
						UGameplayStatics::PlaySoundAtLocation(WeakWorld.Get(), WeakSound.Get(), Location,
							FRotator::ZeroRotator, Volume, Pitch, 0.0f, WeakAttenuation.Get());
					}
				}),
			Delay,
			false);
	}
}

UPDGameplayCueNotify_Tracer::UPDGameplayCueNotify_Tracer()
{
	const auto Load = [](const TCHAR* Folder, const TCHAR* Name) -> USoundBase*
	{
		const FString Path = FString::Printf(TEXT("/Game/PADO/Audio/%s/%s.%s"), Folder, Name, Name);
		ConstructorHelpers::FObjectFinder<USoundBase> Sound(*Path);
		return Sound.Object;
	};
	const auto AddImpacts = [&Load](FPDTracerImpactSounds& Set, std::initializer_list<const TCHAR*> Names)
	{
		for (const TCHAR* Name : Names)
		{
			if (USoundBase* Sound = Load(TEXT("Impact"), Name)) Set.Sounds.Add(Sound);
		}
	};
	// 감쇠(ATT_BulletImpact, 4m 안은 그대로, 54m에서 무음)와 동시 재생 제한(SCON_BulletImpact, 8개),
	// 음량(0.7)은 각 탄착 SoundWave 에셋에 지정돼 있다. ImpactAttenuation을 넣으면 감쇠는 그 값이 우선한다.
	// 표면 번호는 DefaultEngine.ini의 PhysicalSurfaces 순서다(1 Metal, 2 Concrete, 3 Wood, 4 Dirt).
	// 표면이 없거나 표에 없는 표면은 콘크리트로 낸다.
	AddImpacts(ImpactSoundsBySurface.FindOrAdd(SurfaceType1),
		{TEXT("SW_BulletImpact_Metal_01"), TEXT("SW_BulletImpact_Metal_02"), TEXT("SW_BulletImpact_Metal_03")});
	AddImpacts(ImpactSoundsBySurface.FindOrAdd(SurfaceType2),
		{TEXT("SW_BulletImpact_Concrete_01"), TEXT("SW_BulletImpact_Concrete_02")});
	AddImpacts(ImpactSoundsBySurface.FindOrAdd(SurfaceType3),
		{TEXT("SW_BulletImpact_Wood_01"), TEXT("SW_BulletImpact_Wood_02")});
	AddImpacts(ImpactSoundsBySurface.FindOrAdd(SurfaceType4),
		{TEXT("SW_BulletImpact_Dirt_01"), TEXT("SW_BulletImpact_Dirt_02")});
	AddImpacts(DefaultImpactSounds, {TEXT("SW_BulletImpact_Concrete_01"), TEXT("SW_BulletImpact_Concrete_02")});
	// 일반탄 스침 5종. 저격 Tracer BP는 SW_Flyby_Sniper_01~04로 바꾼다.
	for (const TCHAR* Name : {TEXT("SW_Flyby_Bullet_01"), TEXT("SW_Flyby_Bullet_02"), TEXT("SW_Flyby_Bullet_03"),
		TEXT("SW_Flyby_Bullet_04"), TEXT("SW_Flyby_Bullet_05")})
	{
		if (USoundBase* Sound = Load(TEXT("Flyby"), Name)) FlybySounds.Add(Sound);
	}
}

bool UPDGameplayCueNotify_Tracer::OnExecute_Implementation(
	AActor* MyTarget,
	const FGameplayCueParameters& Parameters) const
{
	UWorld* World = MyTarget ? MyTarget->GetWorld() : nullptr;
	const FHitResult* ShotHit = Parameters.EffectContext.GetHitResult();
	if (!World || !ShotHit)
	{
		return false;
	}

	// Fragment는 빗나간 탄도 사거리 끝을 ImpactPoint에 담아 보낸다.
	const FVector End = ShotHit->ImpactPoint;
	const FVector Start = ResolveMuzzleLocation(Parameters, *ShotHit);
	const FVector ToEnd = End - Start;
	const double Distance = ToEnd.Size();

	if (TracerSystem && Distance > UE_KINDA_SMALL_NUMBER)
	{
		// 총구에 붙이지 않는다. 붙이면 날아가는 동안 출발점이 총을 따라 움직인다.
		UNiagaraComponent* Tracer = UNiagaraFunctionLibrary::SpawnSystemAtLocation(
			World,
			TracerSystem,
			Start,
			ToEnd.Rotation(),
			FVector::OneVector,
			/*bAutoDestroy=*/ true,
			/*bAutoActivate=*/ false,
			ENCPoolMethod::AutoRelease);
		if (Tracer)
		{
			// 비행 시간은 활성화할 때 한 번 계산하므로 값을 먼저 넣는다.
			Tracer->SetVariablePosition(PDTracerCue::TracerEndParameter, End);
			Tracer->SetVariableFloat(PDTracerCue::TracerSpeedParameter, TracerSpeed);
			Tracer->SetVariableFloat(PDTracerCue::TracerLengthParameter, TracerLength);
			Tracer->Activate(true);
		}
	}

	TryPlayFlyby(World, Parameters, *ShotHit, Start, End);

	// 대상에 맞아 멈춘 탄의 탄착은 대상 쪽 Cue가 맡는다. 여기까지 내면 두 연출이 겹친다.
	const bool bSurfaceImpact = ShotHit->bBlockingHit && !ShotHit->GetActor();
	if (bSurfaceImpact && World->GetNetMode() != NM_DedicatedServer)
	{
		if (USoundBase* ImpactSound = PickImpactSound(*ShotHit))
		{
			const float Semitones = FMath::FRandRange(-ImpactPitchRangeSemitones, ImpactPitchRangeSemitones);
			// 탄이 도착하는 시각(탄착 이펙트와 같은 시각)에 소리가 청취자까지 오는 시간을 더한다.
			const float ArrivalDelay = static_cast<float>(Distance / FMath::Max(TracerSpeed, 1.0f));
			const float SoundDelay = PDTracerCue::GetSoundTravelDelay(World, End);
			UE_LOG(LogTemp, Verbose, TEXT("TracerImpact %s surface=%d arrival=%.3fs sound=%.3fs"),
				*GetNameSafe(ImpactSound), static_cast<int32>(UPhysicalMaterial::DetermineSurfaceType(ShotHit->PhysMaterial.Get())),
				ArrivalDelay, SoundDelay);
			PDTracerCue::PlaySoundAfter(World, ImpactSound, End, 1.0f, FMath::Pow(2.0f, Semitones / 12.0f),
				ImpactAttenuation, ArrivalDelay + SoundDelay);
		}
	}
	if (ImpactSystem && bSurfaceImpact)
	{
		// 탄 머리가 끝점에 닿는 시각이다. 트레이서와 같은 입력으로 계산할 뿐
		// 트레이서 입자에 의존하지 않는다.
		const float Delay = static_cast<float>(Distance / FMath::Max(TracerSpeed, 1.0f));
		const FRotator ImpactRotation = ShotHit->ImpactNormal.Rotation();
		if (Delay <= UE_KINDA_SMALL_NUMBER)
		{
			PDTracerCue::SpawnImpact(World, ImpactSystem, End, ImpactRotation);
		}
		else
		{
			FTimerHandle ImpactTimer;
			World->GetTimerManager().SetTimer(
				ImpactTimer,
				FTimerDelegate::CreateWeakLambda(
					World,
					[WeakWorld = TWeakObjectPtr<UWorld>(World),
						WeakImpact = TWeakObjectPtr<UNiagaraSystem>(ImpactSystem.Get()),
						End,
						ImpactRotation]()
					{
						PDTracerCue::SpawnImpact(
							WeakWorld.Get(),
							WeakImpact.Get(),
							End,
							ImpactRotation);
					}),
				Delay,
				false);
		}
	}

	return true;
}

FVector UPDGameplayCueNotify_Tracer::ResolveMuzzleLocation(
	const FGameplayCueParameters& Parameters,
	const FHitResult& ShotHit) const
{
	const APDWorldItemActor* Item = Cast<APDWorldItemActor>(Parameters.GetEffectCauser());
	// 사수가 1인칭 정조준 중이면 화면 속 1인칭 총구에서 시작한다(3인칭 총은 몸 옆에 숨어 있다). 다른 화면은 아래처럼 3인칭 총구.
	if (const ATPSCharacterBase* Holder = Item ? Cast<ATPSCharacterBase>(Item->GetOwner()) : nullptr)
	{
		FVector FirstPersonMuzzle;
		if (const UPDFirstPersonAimComponent* FirstPerson = Holder->GetFirstPersonAimComponent();
			FirstPerson && FirstPerson->GetFirstPersonMuzzleLocation(FirstPersonMuzzle))
		{
			return FirstPersonMuzzle;
		}
	}
	const UMeshComponent* ItemMesh = Item ? Item->GetItemMesh() : nullptr;
	if (ItemMesh && !MuzzleSocketName.IsNone() && ItemMesh->DoesSocketExist(MuzzleSocketName))
	{
		return ItemMesh->GetSocketLocation(MuzzleSocketName);
	}

	// 판정 시작점은 서버 값이라 이 화면의 총구와 조금 어긋날 수 있다.
	// 끝점은 그대로이므로 탄은 맞은 자리에 떨어진다.
	return ShotHit.TraceStart;
}

USoundBase* UPDGameplayCueNotify_Tracer::PickImpactSound(const FHitResult& ShotHit) const
{
	const EPhysicalSurface Surface = UPhysicalMaterial::DetermineSurfaceType(ShotHit.PhysMaterial.Get());
	const FPDTracerImpactSounds* Set = ImpactSoundsBySurface.Find(Surface);
	if (!Set || Set->Sounds.IsEmpty())
	{
		Set = &DefaultImpactSounds;
	}
	return Set->Sounds.IsEmpty() ? nullptr : Set->Sounds[FMath::RandRange(0, Set->Sounds.Num() - 1)].Get();
}

void UPDGameplayCueNotify_Tracer::TryPlayFlyby(
	UWorld* World,
	const FGameplayCueParameters& Parameters,
	const FHitResult& ShotHit,
	const FVector& Start,
	const FVector& End) const
{
	if (FlybySounds.IsEmpty() || FlybyRadius <= 0.0f || World->GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	const AActor* Causer = Parameters.GetEffectCauser();
	const AActor* Shooter = Causer ? Causer->GetOwner() : nullptr;
	for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
	{
		const APlayerController* Controller = It->Get();
		if (!Controller || !Controller->IsLocalController() || !Controller->PlayerCameraManager)
		{
			continue;
		}
		// 자기 탄과 자기에게 맞은 탄은 스침이 아니다.
		const APawn* Viewer = Controller->GetPawn();
		if (Viewer && (Viewer == Shooter || Viewer == Causer || ShotHit.GetActor() == Viewer))
		{
			return;
		}
		const FVector Ear = Controller->PlayerCameraManager->GetCameraLocation();
		const FVector Closest = FMath::ClosestPointOnSegment(Ear, Start, End);
		const double Distance = FVector::Dist(Ear, Closest);
		// 카메라 앞에서 멈춘 탄(끝점이 가장 가까움)은 지나간 것이 아니다. 그 소리는 탄착이 맡는다.
		if (Distance > FlybyRadius || Closest.Equals(End, 1.0))
		{
			return;
		}
		USoundBase* Sound = FlybySounds[FMath::RandRange(0, FlybySounds.Num() - 1)];
		const float Volume = FMath::Lerp(1.0f, FlybyEdgeVolume, static_cast<float>(Distance / FlybyRadius));
		// 소리는 다가오는 부분이 약 0.05초 앞에 있다. 가장 가까운 순간에 맞추도록 그만큼 일찍 시작한다.
		const float Delay = FMath::Max(0.0f,
			static_cast<float>(FVector::Dist(Start, Closest) / FMath::Max(TracerSpeed, 1.0f)) - 0.05f);
		PDTracerCue::PlaySoundAfter(World, Sound, Closest, Volume, 1.0f, FlybyAttenuation, Delay);
		return;
	}
}
