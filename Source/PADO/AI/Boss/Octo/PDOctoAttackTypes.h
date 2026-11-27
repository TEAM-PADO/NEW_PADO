// 포함 기능
// - 옥토 공격 공통 틀의 종류·단계·결과와 복제 상태(서버가 확정한 단계·타격 순번·시작 서버 시각·고정 방향·고른 동작).
// - 근접 설정 묶음: 타격 하나의 범위·피해·넉백, 동작 하나와 휘두르는 순간.
// - 돌진 종료 방식(정상·벽·경계/정지), 도약 종료 방식(착지·실패), 바닥 원형 범위 타격(도약 착지·돌 꽂힘), FX와 배율 묶음.
#pragma once

#include "CoreMinimal.h"
#include "Engine/NetSerialization.h"
#include "PDOctoAttackTypes.generated.h"

class UAnimMontage;
class UCameraShakeBase;
class UFXSystemAsset;
class USoundBase;

UENUM(BlueprintType)
enum class EPDOctoAttackType : uint8
{
	None,
	/** 일반 타격 2회 + 큰 마무리 1회의 연타. 돌진 정상 종료 뒤의 연계 근접도 같은 연타(짧은 전조)다. */
	Melee,
	/** 전조 뒤 고정 방향으로 정해진 거리를 구르며 돌진한다(코드 이동). 지나간 구간의 플레이어에게 피해. */
	Charge,
	/** 전조 뒤 고정한 착지점으로 포물선 도약(코드 이동). 유효 지면에 실제 착지하면 착지 범위 피해·넉백 1회. */
	Leap,
	/** 내려찍기로 옥토 둘레에 돌 N개(인원별)를 솟게 한 뒤 하나씩 집어 포물선으로 던진다. 돌이 꽂힌 지점 범위 피해·넉백. */
	Throw,
	/** 2페이즈 변신(공격 아님). 공격 틀의 단계·복제·동작 재생을 빌려 쓴다(변신 시간 동안 Windup 한 단계). 무적·성장은 페이즈 컴포넌트가 맡는다. */
	Transform
};

/** FX 하나와 배율. 나이아가라·Cascade 둘 다 받는다(연출 전용). */
USTRUCT(BlueprintType)
struct FPDOctoFX
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	TObjectPtr<UFXSystemAsset> System;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(ClampMin="0.01"))
	float Scale = 1.0f;
};

/** 소리 하나와 볼륨·음높이(연출 전용). 3D 감쇠·사운드 클래스는 옥토 설정의 공통 값을 쓴다. */
USTRUCT(BlueprintType)
struct FPDOctoSound
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	TObjectPtr<USoundBase> Sound;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(ClampMin="0.0"))
	float Volume = 1.0f;

	/** 1보다 작으면 낮고 무겁게(사람 크기 소리를 큰 몸에 맞출 때). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(ClampMin="0.1", ClampMax="4.0"))
	float Pitch = 1.0f;
};

/** 근처 플레이어 카메라 흔들림(연출 전용). 중심에서 InnerRadius 안은 Scale 그대로, OuterRadius까지 줄어 0이 된다. 플레이어 설정의 흔들림 배율을 곱한다. */
USTRUCT(BlueprintType)
struct FPDOctoCameraShake
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	TSubclassOf<UCameraShakeBase> Shake;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(ClampMin="0.0"))
	float Scale = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(ClampMin="0.0", Units="cm"))
	float InnerRadius = 800.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(ClampMin="0.0", Units="cm"))
	float OuterRadius = 3000.0f;
};

/** 도약이 끝난 방식. 회복 시간·동작이 달라진다. */
UENUM(BlueprintType)
enum class EPDOctoLeapEnd : uint8
{
	None,
	/** 착지점 근처 걸을 수 있는 바닥에 내렸다. 착지 범위 피해를 줬다. */
	Landed,
	/** 공중에서 막혔거나 착지점에 내리지 못해 떨어졌다. 피해 없음, 바닥에 닿은 뒤 일반 회복. */
	Failed
};

/** 돌진이 끝난 방식. 회복 시간·동작과 연계 근접 여부가 달라진다. */
UENUM(BlueprintType)
enum class EPDOctoChargeEnd : uint8
{
	None,
	/** 정해진 거리를 다 갔다(정상 종료). 짧은 회복 뒤 연계 근접을 시도한다. */
	Arrived,
	/** 벽·지형에 부딪혔다. 긴 회복(반격 기회), 연계 없음. */
	Wall,
	/** 아레나 경계에 닿았거나 막힌 것 없이 더 나아가지 못했다. 일반 회복, 연계 없음. */
	Halted
};

UENUM(BlueprintType)
enum class EPDOctoAttackPhase : uint8
{
	None,
	/** 전조. 고정 전에는 표적 쪽으로 돌고, 고정 시점에 방향을 굳힌다. 끝나는 순간 첫 타격을 판정한다. */
	Windup,
	/**
	 * 실행. 근접: Step번째 타격까지의 간격(끝나는 순간 판정). 돌진: 구르기. 도약: Step 0 도움닫기, Step 1 비행, Step 2 실패 낙하.
	 * 투척: Step 0 돌 솟음, 이후 돌마다 집기·조준·던진 뒤·도발 네 구간(Step = 1 + 돌 순번 × 4 + 구간, 도발은 다음 돌이 있을 때만).
	 */
	Execute,
	/** 회복(후딜). 마무리 동작의 남은 부분을 원래 속도로 재생한다. */
	Recovery
};

UENUM(BlueprintType)
enum class EPDOctoAttackResult : uint8
{
	None,
	/** 모든 타격과 회복을 마쳤다. */
	Completed,
	/** 사망·레이드 종료·귀환 초기화·상태 이탈로 즉시 정리됐다. */
	Cancelled
};

/**
 * 동작의 한 구간: 몽타주 섹션 하나. 여러 구간을 순서대로 이어 재생한다(구간 사이는 코드가 섞는다).
 * 섹션 끝에서 다음 섹션으로 흘러가지 않는다. 다음 구간·반복·기본 자세로 돌아가기는 코드가 정한다.
 */
USTRUCT(BlueprintType)
struct FPDOctoAnimClip
{
	GENERATED_BODY()

	/** 재생할 몽타주. 슬롯은 ABP_Octo의 DefaultSlot이어야 한다. 구간을 이어 붙이는 패턴은 자동 블렌드 아웃을 끈다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	TObjectPtr<UAnimMontage> Montage;

	/** Montage의 섹션 이름. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	FName Section;

	/** 목록의 마지막 구간이면 단계가 끝날 때까지 이 구간을 반복한다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	bool bLoop = false;

	/** 이 구간이 앞 동작에서 섞여 들어오는 시간. 음수면 기본값(단계 첫 구간 0.15초, 구간 사이 0.1초). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(Units="s"))
	float BlendInSeconds = -1.0f;

	/** 이 구간에서 다음 동작(다음 구간·다음 단계·기본 자세)으로 섞여 나가는 시간. 다음 동작의 블렌드 인보다 길 때만 쓴다. 음수면 기본값. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(Units="s"))
	float BlendOutSeconds = -1.0f;

	/** 재생할 섹션이 있다(Montage·Section이 유효). */
	bool IsValidClip() const;
	/** 몽타주 시간으로 본 섹션 시작·끝. 섹션이 없으면 0. */
	float GetStartSeconds() const;
	float GetEndSeconds() const;
	/** 원래 속도 기준 섹션 길이. 섹션이 없으면 0. */
	float GetLength() const { return FMath::Max(0.0f, GetEndSeconds() - GetStartSeconds()); }
};

/** 근접 동작 하나(몽타주 섹션). 휘두르는 순간이 서버 판정 시각에 오도록 재생 시작 지점·속도를 맞춘다. */
USTRUCT(BlueprintType)
struct FPDOctoMeleeAnim
{
	GENERATED_BODY()

	/** 재생할 몽타주. 슬롯은 ABP_Octo의 DefaultSlot이어야 한다. 섹션 끝에서 자동 블렌드 아웃으로 기본 자세로 돌아간다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	TObjectPtr<UAnimMontage> Montage;

	/** Montage의 섹션 이름. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	FName Section;

	/** 원래 속도로 재생할 때 휘두르는(맞는) 순간(섹션 시작 기준). 0이면 처음부터 원래 속도로 재생한다. 시험값. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(ClampMin="0.0", Units="s"))
	float StrikeSeconds = 0.0f;

	/** 휘두르는 손 본. 일반 타격 FX를 휘두르는 순간 이 본 위치에 띄운다. 메시에 없으면 옥토 앞쪽에 띄운다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	FName StrikeBone = TEXT("hand_r");

	/** 재생할 섹션이 있다(Montage·Section이 유효). */
	bool IsValidAnim() const;
	/** 동작 길이(원래 속도): 섹션 길이. 섹션이 없으면 0. */
	float GetLength() const;
	/** 몽타주 시간으로 본 섹션 시작. 섹션이 없으면 0. */
	float GetStartSeconds() const;
};

/** 타격 하나가 맞은 대상에게 주는 효과. */
USTRUCT(BlueprintType)
struct FPDOctoStrikeEffect
{
	GENERATED_BODY()

	/** 시험값. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(ClampMin="0.0"))
	float Damage = 10.0f;

	/** 방어구 관통력(공용 피해 계산의 Data.Damage.Penetration). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(ClampMin="0.0"))
	float Penetration = 0.0f;

	/** 타격 중심(일반 타격은 옥토, 마무리는 원 중심)에서 대상 쪽 수평 넉백 속도. 수평·수직이 모두 0이면 넉백하지 않는다. 기절·사망 대상은 공용 넉백이 거부한다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(ClampMin="0.0", Units="cm/s"))
	float KnockbackHorizontalSpeed = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(ClampMin="0.0", Units="cm/s"))
	float KnockbackVerticalSpeed = 0.0f;

	bool HasKnockback() const { return KnockbackHorizontalSpeed > 0.0f || KnockbackVerticalSpeed > 0.0f; }
};

/** 일반 타격(1·2타). 범위는 고정 방향 기준 부채꼴이다. */
USTRUCT(BlueprintType)
struct FPDOctoMeleeStrike
{
	GENERATED_BODY()

	/** 옥토 캡슐 표면에서 대상 캡슐 표면까지의 수평 거리 한계. 시험값. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(ClampMin="0.0", Units="cm"))
	float Reach = 250.0f;

	/** 고정 방향을 가운데로 둔 부채꼴 전체 각도. 시험값. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(ClampMin="1.0", ClampMax="360.0", Units="deg"))
	float AngleDegrees = 120.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	FPDOctoStrikeEffect Effect;
};

/** 큰 마무리(내려찍기). 범위는 옥토 앞 바닥 지점을 중심으로 한 원이다. 균열 FX는 원 중심, 흙먼지 FX는 원 테두리에 띄운다. */
USTRUCT(BlueprintType)
struct FPDOctoFinisherStrike
{
	GENERATED_BODY()

	/** 옥토 캡슐 표면에서 고정 방향으로 원 중심까지의 거리. 중간에 벽이 있으면 벽 앞까지 당긴다. 시험값. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(ClampMin="0.0", Units="cm"))
	float CenterDistance = 150.0f;

	/** 원 반경. 대상 캡슐이 원에 닿으면 맞는다(수평). 시험값. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(ClampMin="1.0", Units="cm"))
	float Radius = 220.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	FPDOctoStrikeEffect Effect;
};

/** 바닥 중심 원형 범위 타격(도약 착지·돌 꽂힘 공용). */
USTRUCT(BlueprintType)
struct FPDOctoLeapStrike
{
	GENERATED_BODY()

	/** 원 반경. 대상 캡슐이 원에 닿으면 맞는다(수평). 시험값. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(ClampMin="1.0", Units="cm"))
	float Radius = 300.0f;

	/** 착지점 바닥과 대상 발 높이 차이 한계(다른 층 제외). 착지점에서 대상까지 가림도 확인한다. 시험값. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(ClampMin="0.0", Units="cm"))
	float HeightTolerance = 100.0f;

	/** 넉백은 착지점에서 대상 쪽(바깥)으로 민다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	FPDOctoStrikeEffect Effect;
};

/** 서버가 확정한 공격 상태. 참가자는 이 값으로 동작을 맞춘다(단계가 바뀔 때만 복제된다). */
USTRUCT(BlueprintType)
struct FPDOctoAttackState
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly)
	EPDOctoAttackType Type = EPDOctoAttackType::None;

	UPROPERTY(BlueprintReadOnly)
	EPDOctoAttackPhase Phase = EPDOctoAttackPhase::None;

	/** Windup은 0, Execute는 이번 간격 끝에 판정할 타격 순번(1부터). */
	UPROPERTY(BlueprintReadOnly)
	uint8 Step = 0;

	/** 현재 단계를 시작한 서버 시각. 늦게 받은 참가자가 동작 위치를 맞춘다. */
	UPROPERTY(BlueprintReadOnly)
	float PhaseStartServerTime = 0.0f;

	/** 고정한 수평 방향. 고정 전에는 시작 순간 표적 방향이다. 예고 표시와 판정이 같은 값을 쓴다. */
	UPROPERTY(BlueprintReadOnly)
	FVector_NetQuantizeNormal LockedDirection = FVector::ForwardVector;

	UPROPERTY(BlueprintReadOnly)
	bool bLocked = false;

	/** 공격마다 바뀐다. 참가자가 같은 단계의 새 공격을 구분한다. */
	UPROPERTY(BlueprintReadOnly)
	uint8 AttackId = 0;

	/** 1·2타에 고른 일반 타격 동작(설정 MeleeNormalAnims 순번). 모든 기기가 같은 동작을 재생한다. */
	UPROPERTY(BlueprintReadOnly)
	uint8 FirstAnim = 0;

	UPROPERTY(BlueprintReadOnly)
	uint8 SecondAnim = 0;

	/** 근접: 돌진 정상 종료 뒤 연계 근접이다(짧은 전조). */
	UPROPERTY(BlueprintReadOnly)
	bool bCombo = false;

	/** 돌진: 끝난 방식(회복 단계에서 정해진다). */
	UPROPERTY(BlueprintReadOnly)
	EPDOctoChargeEnd ChargeEnd = EPDOctoChargeEnd::None;

	/** 도약: 끝난 방식(실패 낙하·회복 단계에서 정해진다). */
	UPROPERTY(BlueprintReadOnly)
	EPDOctoLeapEnd LeapEnd = EPDOctoLeapEnd::None;
};
