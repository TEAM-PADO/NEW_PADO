// 포함 기능
// - 옥토 2페이즈(D11~D14). 서버: HP 임계 예약 → (StateTree Transform 상태가) 변신 시작 → 변신 끝 → 재개 대기. 귀환 완료에서 1페이즈로 초기화.
// - 예약: 피해 이벤트로만 검사한다(폴링 없음). 같은 피해로 HP 0이면 사망이 먼저다. 예약 뒤에는 새 공격·돌진 연계를 시작하지 않는다.
// - 변신: 남은 돌 정리, 공격 틀의 Transform 단계(동작·시작 FX 재생), 공용 피해 GE(UPDGE_Damage 계열) 적용 거부(무적), 플레이어 겹침 허용,
//   몸 성장(메시 상대 크기·캡슐, 발 높이 고정). 커진 캡슐이 자리에서 걸리면 가까운 빈자리로 옮기며 키우고, 없으면 메시만 키운다.
// - 2페이즈: 옥토가 2페이즈 배율 설정(UPDOctoConfigData::MakePhase2Config)을 쓰고, 이동 속도 배율·몸 색 강조·오라 FX를 적용한다.
// - 복제: 페이즈·변신 시작 서버 시각·캡슐 성장 여부. 각 기기가 같은 값으로 크기·색·오라를 맞춘다(늦게 들어온 참가자 포함).
// - 컷신(향후)은 이 서버 상태(변신 시작 시각·시간)에 붙인다. 카메라·입력은 바꾸지 않는다.
#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "PDOctoPhaseComponent.generated.h"

class APDOcto;
class UFXSystemComponent;
class UPDOctoConfigData;
struct FPDDamageEvent;

UENUM(BlueprintType)
enum class EPDOctoPhase : uint8
{
	Phase1,
	/** 변신 중(무적, 몸이 커진다). */
	Transforming,
	Phase2
};

USTRUCT(BlueprintType)
struct FPDOctoPhaseState
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly)
	EPDOctoPhase Phase = EPDOctoPhase::Phase1;

	/** 변신을 시작한 서버 시각. 성장 진행률의 기준이다. */
	UPROPERTY(BlueprintReadOnly)
	float TransformStartServerTime = 0.0f;

	/** 캡슐도 키운다(변신 자리·옮길 자리에 커진 캡슐이 들어간다). false면 메시만 키운다. */
	UPROPERTY(BlueprintReadOnly)
	bool bGrowCapsule = true;
};

UCLASS(ClassGroup=(PADO), meta=(BlueprintSpawnableComponent))
class PADO_API UPDOctoPhaseComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UPDOctoPhaseComponent();

	UFUNCTION(BlueprintPure, Category="PADO|Boss|Octo")
	EPDOctoPhase GetPhase() const { return State.Phase; }
	bool IsPhase2() const { return State.Phase == EPDOctoPhase::Phase2; }
	bool IsTransforming() const { return State.Phase == EPDOctoPhase::Transforming; }
	/** 서버: HP 임계로 변신이 예약됐고 아직 시작하지 않았다. 새 공격·돌진 연계를 시작하지 않는다. */
	bool IsTransformPending() const { return bTransformPending; }
	/** 2페이즈 배율을 적용한 설정. 2페이즈가 아니면 null. */
	const UPDOctoConfigData* GetPhase2Config() const { return Phase2Config; }

	/** 서버: 예약된 변신을 시작한다(Transform 상태 진입). 공격 중이면 실패한다. */
	bool BeginTransform();
	/** 서버: 변신 시간이 지났으면 2페이즈로 넘어간다(무적 해제). 이미 2페이즈면 true. */
	bool TryCompleteTransform();
	/** 서버: 2페이즈가 된 뒤 공격을 기다리는 시간이 끝났다. */
	bool IsResumeWaitOver() const;
	/** 서버: 사망·레이드 종료·정지. 변신 중이면 바로 2페이즈 크기로 끝내고 무적을 푼다. */
	void StopTransform();
	/** 서버: 귀환 완료(기반 귀환 초기화 성공 뒤). 예약·변신 이력·크기·속도·색을 1페이즈로 되돌린다. */
	void ResetPhase();
	/** 변신 시작 후 흐른 비율(0~1). */
	float GetTransformAlpha() const;
	/** 지금 몸 배율(1페이즈 1, 변신 중 커지는 중, 2페이즈 Phase2GrowthScale). 모든 기기. */
	float GetGrowthScale() const { return AppliedScale; }

protected:
#if WITH_DEV_AUTOMATION_TESTS
	friend class FPDOctoPhaseTest;
#endif
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

private:
	APDOcto* GetOcto() const;
	const UPDOctoConfigData& GetBaseConfig() const;
	float GetServerTime() const;
	void HandleDamaged(const FPDDamageEvent& Event);
	/** 서버: 피해 이벤트 뒤의 HP로 예약 여부를 판단한다. */
	void CheckTransformThreshold(float NewHealth, float MaxHealth);
	void SetState(EPDOctoPhase Phase, bool bGrowCapsule);
	UFUNCTION()
	void OnRep_State(const FPDOctoPhaseState& PreviousState);
	/** 페이즈에 맞춰 크기·설정·속도·색·오라를 맞춘다(모든 기기). */
	void ApplyState(EPDOctoPhase PreviousPhase);
	/** 성장 비율(0 = 1페이즈, 1 = 2페이즈)대로 메시·캡슐을 맞춘다. 서버는 발 높이를 지키도록 위치도 옮긴다. */
	void ApplyGrowth(float Alpha);
	void ApplyColor(float Alpha);
	void SetImmune(bool bImmune);
	/** 서버: 커진 캡슐이 들어갈 자리(지금 자리 또는 가까운 빈자리)를 찾는다. 없으면 false. */
	bool FindGrowthSpot(FVector& OutLocation) const;

	UPROPERTY(ReplicatedUsing=OnRep_State)
	FPDOctoPhaseState State;

	/** 2페이즈 배율 설정(각 기기가 만든다). */
	UPROPERTY(Transient)
	TObjectPtr<UPDOctoConfigData> Phase2Config;

	bool bTransformPending = false;
	/** 서버: 2페이즈가 된 월드 시각(재개 대기). */
	double Phase2StartTime = -1.0;
	bool bBaseCaptured = false;
	float BaseCapsuleRadius = 0.0f;
	float BaseCapsuleHalfHeight = 0.0f;
	FVector BaseMeshLocation = FVector::ZeroVector;
	FVector BaseMeshScale = FVector::OneVector;
	float BaseMaxWalkSpeed = 0.0f;
	/** 서버: 변신 시작 위치와 옮길 자리까지의 수평 이동(커진 캡슐이 들어가는 자리). */
	FVector TransformStartLocation = FVector::ZeroVector;
	FVector TransformShift = FVector::ZeroVector;
	/** 마지막으로 적용한 몸 배율·캡슐 배율·수평 이동(같은 값이면 다시 맞추지 않는다). */
	float AppliedScale = 1.0f;
	float AppliedCapsuleScale = 1.0f;
	FVector AppliedShift = FVector::ZeroVector;
	FDelegateHandle DamagedHandle;
	FDelegateHandle ImmunityQueryHandle;
	TWeakObjectPtr<UFXSystemComponent> AuraFX;
	/** 서버: 컨트롤러 수색 이동 속도의 1페이즈 값(2페이즈 이동 속도 배율을 곱하기 전). */
	TOptional<float> BaseSearchSpeed;
	/** 서버: 수색 이동 속도에 페이즈 이동 속도 배율을 적용한다(보폭이 커진 만큼). */
	void ApplySearchSpeed(float Scale);
};
