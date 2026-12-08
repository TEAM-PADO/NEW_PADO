#pragma once

#include "CoreMinimal.h"
#include "GameplayCueNotify_Static.h"
#include "Engine/EngineTypes.h"
#include "PDGameplayCueNotify_Tracer.generated.h"

class UNiagaraSystem;
class USoundAttenuation;
class USoundBase;

/** 한 표면에서 무작위로 고를 탄착 소리들. */
USTRUCT(BlueprintType)
struct FPDTracerImpactSounds
{
	GENERATED_BODY()

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Impact")
	TArray<TObjectPtr<USoundBase>> Sounds;
};

/**
 * 총구에서 이번 발이 멈춘 곳까지 날아가는 탄을 재생하고, 대상이 아닌 것에 막힌
 * 탄이면 도착하는 시각에 끝점에서 탄착 연출을 재생한다.
 *
 * Execute Gameplay Cue Fragment의 Play At Shot End로 실행한다. 끝점과 막힘
 * 여부는 Cue의 HitResult가 알려 준다. 출발점은 재생하는 쪽이 자기 화면의
 * 아이템 소켓에서 직접 구한다. 서버가 구한 소켓 위치는 다른 클라이언트의
 * 애니메이션 포즈와 다를 수 있다.
 *
 * 연사 무기용이라 실행마다 액터를 스폰하지 않는 Static Notify다. 탄착 지연은
 * 월드 타이머로 건다. 트레이서 입자 상태에 묶지 않으므로 트레이서가 컬링돼도
 * 탄착은 제자리에 제시간에 나온다.
 */
UCLASS(Blueprintable, meta = (DisplayName = "PD Tracer Cue Notify"))
class PADO_API UPDGameplayCueNotify_Tracer : public UGameplayCueNotify_Static
{
	GENERATED_BODY()

public:
	/** 탄착(재질별)·스침 기본 소리를 넣는다. 무기별 Tracer BP에서 바꾸면 그 값을 쓴다. */
	UPDGameplayCueNotify_Tracer();

	virtual bool OnExecute_Implementation(
		AActor* MyTarget,
		const FGameplayCueParameters& Parameters) const override;

	/**
	 * 날아가는 탄이다. User.TracerEnd(Position), User.TracerSpeed,
	 * User.TracerLength를 받아 스폰 위치에서 TracerEnd까지 날아가야 한다.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Tracer")
	TObjectPtr<UNiagaraSystem> TracerSystem;

	/** 탄이 출발하는 아이템 메시 소켓이다. 찾지 못하면 판정 시작점에서 출발한다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Tracer")
	FName MuzzleSocketName = TEXT("Muzzle");

	/** 탄이 날아가는 속도다. 탄착 지연도 이 값으로 계산하므로 값은 여기 하나뿐이다. */
	UPROPERTY(
		EditDefaultsOnly,
		BlueprintReadOnly,
		Category = "Tracer",
		meta = (ClampMin = "1.0", UIMin = "1000.0", UIMax = "100000.0", Units = "cm/s"))
	float TracerSpeed = 20000.0f;

	/** 탄의 길이다. 머리가 끝점에서 멈춘 뒤 꼬리가 따라 들어오면 사라진다. */
	UPROPERTY(
		EditDefaultsOnly,
		BlueprintReadOnly,
		Category = "Tracer",
		meta = (ClampMin = "0.0", UIMax = "1000.0", Units = "cm"))
	float TracerLength = 300.0f;

	/**
	 * 대상이 아닌 것에 막힌 탄이 도착할 때 끝점에서 재생한다. 비우면 탄착 연출이 없다.
	 * 대상에 맞은 탄은 재생하지 않는다. 그 연출은 OnFirstHit의 Cue가 맡는다.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Impact")
	TObjectPtr<UNiagaraSystem> ImpactSystem;

	/**
	 * 대상이 아닌 것에 막힌 탄이 도착할 때 끝점의 물리 표면(SurfaceType)으로 고르는 탄착 소리.
	 * 표에 없는 표면은 DefaultImpactSounds를 쓴다. 둘 다 비면 소리가 없다. 피치는 ±ImpactPitchRange로 흔든다.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Impact|Audio")
	TMap<TEnumAsByte<EPhysicalSurface>, FPDTracerImpactSounds> ImpactSoundsBySurface;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Impact|Audio")
	FPDTracerImpactSounds DefaultImpactSounds;

	/** 비우면 소리 에셋의 감쇠 설정을 쓴다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Impact|Audio")
	TObjectPtr<USoundAttenuation> ImpactAttenuation;

	/** 무작위 피치 폭(반음). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Impact|Audio", meta = (ClampMin = "0.0", ClampMax = "12.0"))
	float ImpactPitchRangeSemitones = 1.0f;

	/**
	 * 다른 사람이 쏜 탄이 이 화면의 카메라 가까이 지나갈 때 가장 가까운 지점에서 재생한다(이 화면에서만).
	 * 자기 탄, 자기에게 맞은 탄은 내지 않는다. 비우면 스침 소리가 없다.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Flyby")
	TArray<TObjectPtr<USoundBase>> FlybySounds;

	/** 탄도와 카메라 사이 거리가 이 안이면 스침으로 본다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Flyby", meta = (ClampMin = "0.0", Units = "cm"))
	float FlybyRadius = 300.0f;

	/** 반경 끝에서의 음량 배율. 가장 가까이 지나가면 1이다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Flyby", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float FlybyEdgeVolume = 0.4f;

	/** 비우면 소리 에셋의 감쇠 설정을 쓴다. 방향감이 나도록 공간화되는 감쇠를 권장한다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Flyby")
	TObjectPtr<USoundAttenuation> FlybyAttenuation;

	/** 출발점이다. 아이템 소켓을 찾지 못하면 판정 시작점으로 물러선다. */
	FVector ResolveMuzzleLocation(
		const FGameplayCueParameters& Parameters,
		const FHitResult& ShotHit) const;

private:
	USoundBase* PickImpactSound(const FHitResult& ShotHit) const;
	void TryPlayFlyby(UWorld* World, const FGameplayCueParameters& Parameters, const FHitResult& ShotHit,
		const FVector& Start, const FVector& End) const;
};
