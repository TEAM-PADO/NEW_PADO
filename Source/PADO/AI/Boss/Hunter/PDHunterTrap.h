// 포함 기능
// - 사냥꾼이 던지는 덫. 비행 → 착지 → 활성화 대기 0.5초 → 활성 → 발동(속박 최대 2초) → 제거
// - 표시 메시(기본 Cube, BP에서 교체)와 판정 충돌(비행·총격 겸용 Body, 발동 Trigger) 분리
// - 자체 ASC와 체력 60. 기존 총격 → 대상 ASC → 피해 GE 경로로 피해를 받고 체력 0이면 파괴
// - 속박: 기존 UPDGE_MoveSpeedMultiplier를 배율 0으로 적용하고 State.Rooted를 부여. 걷기 속도만 제한한다.
//   점프·Traversal 차단은 플레이어·Traversal 담당자가 State.Rooted를 검사해야 한다(미연결).
// - 해제 후 State.RootProtected 3초. 모든 덫이 발동 전에 확인한다.
// - 착지 판정(ValidateLanding): 경사·지지면(중심+가장자리 4점)·박힘·설치 표면. 투척 예측과 실제 착지가 같은 판정을 쓰고,
//   실패하면 활성화하지 않고 제거한다.
#pragma once

#include "CoreMinimal.h"
#include "AbilitySystemInterface.h"
#include "Chaos/ChaosEngineInterface.h"
#include "GameFramework/Actor.h"
#include "GameplayEffect.h"
#include "GameplayEffectTypes.h"
#include "NativeGameplayTags.h"
#include "PADO/Character/Enum/PDLifeState.h"
#include "PDHunterTrap.generated.h"

class APDCharacterBase;
class UBoxComponent;
class UPDAbilitySystemComponent;
class UPDCombatAttributeSet;
class UPDHealthAttributeSet;
class UProjectileMovementComponent;
class USphereComponent;
class USoundBase;
class USoundAttenuation;
class UStaticMesh;
class UStaticMeshComponent;
struct FPDDamageEvent;

/** 덫에 속박된 동안. 플레이어·Traversal 담당자가 점프·Traversal 차단에 쓸 계약 태그다. */
PADO_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(TAG_PD_State_Rooted);
/** 속박 해제 후 재속박 보호. 같은 덫뿐 아니라 모든 덫이 발동 전에 확인한다. */
PADO_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(TAG_PD_State_RootProtected);

/** 재속박 보호 GE. 지속 시간은 적용하는 덫이 정하고 태그는 Spec의 DynamicGrantedTags로 준다. */
UCLASS()
class PADO_API UPDGE_HunterTrapProtection : public UGameplayEffect
{
	GENERATED_BODY()
public:
	UPDGE_HunterTrapProtection();
};

UENUM(BlueprintType)
enum class EPDHunterTrapState : uint8
{
	/** 손에서 놓여 날아가는 중. */
	Flying,
	/** 착지 후 활성화를 기다림. 발동하지 않는다. */
	Arming,
	/** 압력판 활성. 반경 안의 플레이어 1명에게 발동한다. */
	Armed,
	/** 플레이어를 붙잡음. 속박이 끝나면 덫을 제거한다. */
	Triggered
};

/** 착지 판정 결과. Valid만 활성화 대기로 넘어간다. 나머지는 실패 사유다(디버그·시험용). */
UENUM(BlueprintType)
enum class EPDHunterTrapLandingResult : uint8
{
	Valid,
	/** 막힌 충돌이 아니다. */
	NoHit,
	/** 충돌체 안에서 시작했다(관통·박힘). */
	Embedded,
	/** 충돌면이나 지지면이 허용 경사보다 가파르다(줄기·벽 포함). */
	TooSteep,
	/** 설치 금지 표면(태그·Foliage·지정 메시·물리 표면). */
	NonPlaceableSurface,
	/** 덫 아래 짧은 거리 안에 지지면이 없다(공중). */
	NoSupport,
	/** 덫 가장자리 아래 지지면이 없거나 높이 차가 크다(걸침). */
	EdgeUnsupported
};

UCLASS(Blueprintable)
class PADO_API APDHunterTrap : public AActor, public IAbilitySystemInterface
{
	GENERATED_BODY()

public:
	APDHunterTrap();

	virtual UAbilitySystemComponent* GetAbilitySystemComponent() const override;

	/** 서버. 생성 직후 한 번 호출해 비행을 시작한다. */
	void Launch(const FVector& Velocity);

	/** 던진 사냥꾼과 붙은 장비. 비행 충돌·투척 예측·착지 판정이 모두 이 목록을 무시한다. */
	static void GetThrowerIgnoredActors(const AActor* Thrower, TArray<AActor*>& OutActors);

	/**
	 * 투척 예측(기본 객체에서 호출)과 실제 착지가 함께 쓰는 착지 판정. 여러 번 불러도 상태를 바꾸지 않는다.
	 * Hit: 비행 충돌 또는 예측 궤적의 첫 충돌. 저렴한 검사(관통·경사·표면)부터 보고 실패하면 바로 돌아간다.
	 * 지지면: 덫 상자 모양으로 짧게 내려 쓸어 1회, 가장자리 4점을 짧게 1회씩 확인한다(최대 5회, 고정).
	 * 검사 채널·응답은 비행 충돌과 같은 Body 설정을 쓴다. OutLanding은 지지면에 맞춘 착지 위치·회전이다.
	 */
	EPDHunterTrapLandingResult ValidateLanding(const UWorld& World, const FHitResult& Hit,
		const TArray<AActor*>& IgnoredActors, FTransform& OutLanding) const;

	/** 지금 붙잡고 있는 플레이어. 속박이 끝나면 덫이 제거되므로 덫이 유효하고 이 값이 같으면 같은 속박이다. */
	UFUNCTION(BlueprintPure, Category="PADO|Boss|Hunter|Trap")
	APDCharacterBase* GetCapturedPlayer() const { return CapturedPlayer; }

	UFUNCTION(BlueprintPure, Category="PADO|Boss|Hunter|Trap")
	EPDHunterTrapState GetTrapState() const { return State; }

	/** 현재 상태에 들어간 서버 시각(GameState 서버 시각 기준). 펼침·점멸 연출의 시작점이다. */
	UFUNCTION(BlueprintPure, Category="PADO|Boss|Hunter|Trap")
	float GetStateServerTime() const { return StateServerTime; }

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	/** 서버와 클라이언트에서 상태가 바뀔 때 호출된다. 비행·착지·펼침·점멸·발동 연출을 BP에서 연결한다. */
	UFUNCTION(BlueprintImplementableEvent, Category="PADO|Boss|Hunter|Trap")
	void BP_TrapStateChanged(EPDHunterTrapState NewState);

	/** 비행 충돌과 총격 판정을 겸한다. Pawn 객체 유형이라 기존 총격 대상 판정을 통과하고, 플레이어 이동은 막지 않는다. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="PADO|Boss|Hunter|Trap")
	TObjectPtr<UBoxComponent> Body;
	/** 표시 전용. 충돌이 없으므로 BP에서 메시만 바꿔도 판정은 그대로다. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="PADO|Boss|Hunter|Trap")
	TObjectPtr<UStaticMeshComponent> Mesh;
	/** 압력판 반경. 활성화된 서버 덫만 겹침 이벤트를 켠다. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="PADO|Boss|Hunter|Trap")
	TObjectPtr<USphereComponent> Trigger;
	UPROPERTY(VisibleAnywhere, Category="PADO|Boss|Hunter|Trap")
	TObjectPtr<UProjectileMovementComponent> Movement;
	UPROPERTY(VisibleAnywhere, Category="PADO|Boss|Hunter|Trap")
	TObjectPtr<UPDAbilitySystemComponent> AbilitySystem;
	UPROPERTY()
	TObjectPtr<UPDHealthAttributeSet> HealthAttributes;
	/** 피해 계산이 대상의 방어 등급을 읽는다. 등급 0. */
	UPROPERTY()
	TObjectPtr<UPDCombatAttributeSet> CombatAttributes;

	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Hunter|Trap", meta=(ClampMin="1.0"))
	float MaxHealth = 60.0f;
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Hunter|Trap", meta=(ClampMin="0.0", Units="s"))
	float ArmSeconds = 0.5f;
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Hunter|Trap", meta=(ClampMin="0.0", Units="s"))
	float RootSeconds = 2.0f;
	/** 속박 발동 순간 덫 위치에서 한 번 재생한다. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Hunter|Trap|Audio")
	TObjectPtr<USoundBase> CatchSound;
	/** 총격으로 부서질 때 덫 위치에서 한 번 재생한다. 감쇠는 잡힘 소리와 같은 반경을 쓴다. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Hunter|Trap|Audio")
	TObjectPtr<USoundBase> BreakSound;
	/** 바닥에 착지해 활성화 대기(Arming)에 들어갈 때 덫 위치에서 한 번 재생한다. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Hunter|Trap|Audio")
	TObjectPtr<USoundBase> LandSound;
	/** 이 거리까지 원래 음량으로 재생한다. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Hunter|Trap|Audio", meta=(ClampMin="0.0", Units="cm"))
	float CatchSoundInnerRadius = 200.0f;
	/** 내부 반경 밖에서 음량이 0까지 감소하는 추가 거리. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Hunter|Trap|Audio", meta=(ClampMin="1.0", Units="cm"))
	float CatchSoundFalloffDistance = 1800.0f;
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Hunter|Trap", meta=(ClampMin="0.0", Units="s"))
	float ProtectionSeconds = 3.0f;
	/** 이 시간 안에 바닥에 닿지 못하면 착지 불가로 보고 제거한다. 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Hunter|Trap", meta=(ClampMin="0.1", Units="s"))
	float MaxFlightSeconds = 3.0f;
	/**
	 * 착지 허용 경사(월드 상향과 충돌면·지지면 법선 사이 각). 넘으면 줄기·벽·급경사로 보고 제거한다.
	 * 기존 기준(법선 Z 0.7 ≈ 45.6도)을 옮긴 시험값이다. 실제 지형에서 조정한다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Hunter|Trap|Landing", meta=(ClampMin="0.0", ClampMax="89.0", Units="deg"))
	float MaxLandingSlopeDegrees = 45.0f;
	/** 덫 바닥과 지지면 사이 허용 높이 차. 이보다 멀면 공중(또는 걸침)으로 본다. 낮은 턱·울퉁불퉁한 땅을 받도록 25cm(난이도 상향 H4). */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Hunter|Trap|Landing", meta=(ClampMin="1.0", Units="cm"))
	float MaxSupportGapCm = 25.0f;
	/** 가장자리 지지 검사점 위치. 덫 판정 상자 반폭에 대한 비율이다. 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Hunter|Trap|Landing", meta=(ClampMin="0.1", ClampMax="1.0"))
	float SupportProbeExtentRatio = 0.8f;
	/** 이 태그가 붙은 액터·컴포넌트 위에는 설치하지 않는다(나무 BP, 수관·가지 컴포넌트 등). */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Hunter|Trap|Landing")
	FName NonPlaceableSurfaceTag = TEXT("PD.Hunter.TrapBlocked");
	/** 이 태그가 붙은 액터·컴포넌트는 아래 Foliage·메시·물리 표면 규칙보다 우선해 설치를 허용한다(금지 태그는 이긴다). */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Hunter|Trap|Landing")
	FName PlaceableSurfaceTag = TEXT("PD.Hunter.TrapSurface");
	/**
	 * 켜면 Foliage 도구로 칠한 인스턴스(나무·덤불)에는 설치하지 않는다. 지형·일반 메시·HISM 플랫폼은 영향이 없다.
	 * 기본은 꺼짐(난이도 상향 H4: 풀밭에도 설치). 나무 줄기·수관은 경사·지지면·금지 태그 검사로 거른다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Hunter|Trap|Landing")
	bool bRejectFoliageInstances = false;
	/** 이 메시를 쓰는 StaticMesh·(H)ISM 컴포넌트 위에는 설치하지 않는다. 경로만 비교하고 불러오지 않는다. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Hunter|Trap|Landing")
	TArray<TSoftObjectPtr<UStaticMesh>> NonPlaceableMeshes;
	/** 이 물리 표면 위에는 설치하지 않는다. 비어 있으면 물리 재질을 조회하지 않는다. 지지면 검사 결과로만 판정한다. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Hunter|Trap|Landing")
	TArray<TEnumAsByte<EPhysicalSurface>> NonPlaceableSurfaces;

private:
	/** 경사 → 설치 표면 순서의 저렴한 판정. */
	EPDHunterTrapLandingResult CheckSurface(const FHitResult& Hit) const;
	bool IsPlaceableSurface(const FHitResult& Hit) const;
	void SetState(EPDHunterTrapState NewState);
	UFUNCTION()
	void OnRep_State();
	UFUNCTION()
	void HandleProjectileStop(const FHitResult& Hit);
	void Arm();
	UFUNCTION()
	void HandleTriggerOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor, UPrimitiveComponent* OtherComp,
		int32 OtherBodyIndex, bool bFromSweep, const FHitResult& SweepResult);
	/** 압력판 위의 발동 가능한 플레이어 중 중심에 가장 가까운 1명을 붙잡는다. */
	void TryTrigger();
	void Capture(APDCharacterBase& Player, UAbilitySystemComponent& PlayerAbilitySystem);
	UFUNCTION(NetMulticast, Unreliable)
	void MulticastPlayCatchSound(FVector Location);
	UFUNCTION(NetMulticast, Unreliable)
	void MulticastPlayBreakSound(FVector Location);
	void PlayTrapSound(USoundBase* Sound, const FVector& Location);
	UPROPERTY(Transient)
	TObjectPtr<USoundAttenuation> CatchSoundAttenuation;
	/** 속박 효과를 이 덫의 핸들로만 지우고 보호를 준다. 여러 번 불려도 한 번만 처리한다. */
	void ReleaseCapture(bool bApplyProtection);
	void HandleDamaged(const FPDDamageEvent& Event);
	UFUNCTION()
	void HandleCapturedLifeStateChanged(EPDLifeState PreviousState, EPDLifeState NewState);
	UFUNCTION()
	void HandleCapturedDestroyed(AActor* DestroyedActor);
	UFUNCTION()
	void HandleCapturedControllerChanged(APawn* Pawn, AController* OldController, AController* NewController);
	void Expire();

	UPROPERTY(ReplicatedUsing=OnRep_State)
	EPDHunterTrapState State = EPDHunterTrapState::Flying;
	UPROPERTY(Replicated)
	float StateServerTime = 0.0f;
	UPROPERTY(Replicated)
	TObjectPtr<APDCharacterBase> CapturedPlayer;

	TWeakObjectPtr<UAbilitySystemComponent> CapturedAbilitySystem;
	FActiveGameplayEffectHandle RootHandle;
	/** 비행 제한·활성화 대기·속박 시간 중 현재 상태의 하나만 쓴다. */
	FTimerHandle StateTimer;
	FDelegateHandle DamagedHandle;
#if WITH_DEV_AUTOMATION_TESTS
	// 시험은 덫 효과 없이 붙잡은 플레이어만 바꿔 덫 반응 순서·해제를 확인한다.
	friend class FPDHunterTargetPriorityTest;
	friend class FPDHunterTrapThrowTest;
	friend class FPDHunterTrapDropTest;
	friend class FPDHunterTrapShotTest;
	friend class FPDHunterTrapLandingTest;
#endif
};
