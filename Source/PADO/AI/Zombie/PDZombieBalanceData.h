// 포함 기능
// - 카르카스 좀비 전체 공통 값(소음 생성 규칙·예산, 빅원 방해 좀비 파견 규칙, 포위, 판단·성능)을 담는 데이터 에셋
// - 좀비 종류별 값(체력·속도·공격·감지 등)은 종류별 수치 에셋(UPDZombieStatsData)에 있다
// - 값은 쓸 때마다 읽어 PIE 중에 고쳐도 다음 계산부터 반영된다
#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "PDZombieBalanceData.generated.h"

/** 레이드 시작 인원 1~4명별 값. 범위 밖 인원은 가까운 값을 쓴다. */
USTRUCT(BlueprintType)
struct PADO_API FPDZombiePlayerCountValues
{
	GENERATED_BODY()

	FPDZombiePlayerCountValues() = default;
	FPDZombiePlayerCountValues(const int32 InOne, const int32 InTwo, const int32 InThree, const int32 InFour)
		: OnePlayer(InOne), TwoPlayers(InTwo), ThreePlayers(InThree), FourPlayers(InFour) {}

	int32 Get(int32 PlayerCount) const;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="PADO|Zombie", meta=(DisplayName="1인", ClampMin="0"))
	int32 OnePlayer = 0;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="PADO|Zombie", meta=(DisplayName="2인", ClampMin="0"))
	int32 TwoPlayers = 0;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="PADO|Zombie", meta=(DisplayName="3인", ClampMin="0"))
	int32 ThreePlayers = 0;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="PADO|Zombie", meta=(DisplayName="4인", ClampMin="0"))
	int32 FourPlayers = 0;
};

/**
 * 좀비 전체 공통 값. 프로젝트에 하나(`DA_ZombieBalance`)만 둔다.
 * 레이드 시작 때 정하는 값(생성 예산·파견 일정)은 다음 레이드부터, 나머지는 다음 계산부터 적용된다.
 */
UCLASS(BlueprintType, meta=(DisplayName="좀비 밸런스 데이터 (Zombie Balance Data)"))
class PADO_API UPDZombieBalanceData : public UDataAsset
{
	GENERATED_BODY()

public:
	/** 공용 에셋 경로. 패키징 포함은 `DefaultGame.ini`의 CommonCookAssets에 등록되어 있다. */
	static const TCHAR* AssetPath;

	/** 공용 에셋 값. 에셋을 찾지 못하면 코드 기본값을 쓴다(경고 1회). */
	static const UPDZombieBalanceData& Get();
	/** 테스트가 에셋 값과 무관한 값으로 검증할 때 지정한다. nullptr이면 해제. */
	static void SetOverride(const UPDZombieBalanceData* Data);

	/** 생성 최소 수보다 작지 않게 맞춘 최대 생성 수. */
	int32 GetMaxSpawnCount() const { return FMath::Max(MinSpawnCount, MaxSpawnCount); }
	/** 첫 파견·파견 간격보다 길지 않게 맞춘 포효 선행 시간. */
	float GetWarningLeadSeconds() const;

	// ── 소음 생성 ──

	/** 플레이어 총성 1발이 소음 구역에 더하는 점수. 샷건도 발사 1회로 센다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="소음 생성", meta=(DisplayName="총성 점수", ClampMin="0"))
	int32 GunshotPoints = 1;
	/** 플레이어가 일으킨 폭발 1회가 더하는 점수. 총성보다 크면 좀비가 큰 소리로 다룬다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="소음 생성", meta=(DisplayName="폭발 점수", ClampMin="0"))
	int32 ExplosionPoints = 3;
	/** 구역 점수가 이 값에 닿으면 생성 지점에서 좀비가 나온다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="소음 생성", meta=(DisplayName="생성 점수", ClampMin="1"))
	int32 SpawnScore = 10;
	/** 이 간격마다 모든 구역 점수가 1점씩 줄어든다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="소음 생성", meta=(DisplayName="점수 1점 감소 간격", ClampMin="0.1", Units="s"))
	float ScoreDecayInterval = 2.0f;
	/** 한 구역에서 생성한 뒤 다시 생성하기까지 기다리는 시간. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="소음 생성", meta=(DisplayName="구역 재사용 대기", ClampMin="0.0", Units="s"))
	float ZoneReuseSeconds = 45.0f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="소음 생성", meta=(DisplayName="한 번에 생성 최소", ClampMin="1"))
	int32 MinSpawnCount = 1;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="소음 생성", meta=(DisplayName="한 번에 생성 최대", ClampMin="1"))
	int32 MaxSpawnCount = 2;
	/** 플레이어에게 이 거리 안에서 보이는 생성 지점은 쓰지 않는다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="소음 생성", meta=(DisplayName="보이면 생성 안 함 거리", ClampMin="0.0", Units="cm"))
	float SpawnVisibleDistance = 3000.0f;
	/** 플레이어 화면 정면 기준 이 각도(좌우 각각) 안이면 보이는 것으로 본다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="소음 생성", meta=(DisplayName="보이면 생성 안 함 시야 반각", ClampMin="0.0", ClampMax="180.0", Units="deg"))
	float SpawnViewHalfAngleDegrees = 60.0f;
	/** 플레이어와 이 거리 안인 생성 지점은 보이지 않아도 쓰지 않는다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="소음 생성", meta=(DisplayName="가까우면 생성 안 함 거리", ClampMin="0.0", Units="cm"))
	float SpawnNearBlockDistance = 1000.0f;
	/** 레이드 하나에서 소음으로 만들 수 있는 좀비 수(모든 구역 합계). 0이면 소음 생성 없음. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="소음 생성", meta=(DisplayName="레이드 누적 생성 예산"))
	FPDZombiePlayerCountValues RaidSpawnBudget = FPDZombiePlayerCountValues(4, 6, 8, 10);

	// ── 빅원 방해 좀비 파견 ──

	/** 레이드 시작 뒤 첫 파견까지 시간. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="방해 좀비 파견", meta=(DisplayName="첫 파견", ClampMin="1.0", Units="s"))
	float FirstDispatchDelay = 60.0f;
	/** 파견과 다음 파견 사이 시간. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="방해 좀비 파견", meta=(DisplayName="파견 간격", ClampMin="1.0", Units="s"))
	float DispatchInterval = 30.0f;
	/** 파견 지점에서 포효한 뒤 좀비가 나오기까지 시간. 첫 파견·간격보다 길면 그 시간으로 줄인다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="방해 좀비 파견", meta=(DisplayName="포효 후 파견까지", ClampMin="0.0", Units="s"))
	float WarningLeadSeconds = 3.0f;
	/** 한 회차에 나오는 방해 좀비 수. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="방해 좀비 파견", meta=(DisplayName="회차당 마리 수"))
	FPDZombiePlayerCountValues DispatchWaveCount = FPDZombiePlayerCountValues(1, 2, 3, 4);
	/** 동시에 살아 있을 수 있는 방해 좀비 수. 가득 차면 그 회차는 포효 없이 건너뛴다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="방해 좀비 파견", meta=(DisplayName="동시 생존 상한"))
	FPDZombiePlayerCountValues DispatchAliveCap = FPDZombiePlayerCountValues(4, 6, 8, 10);

	// ── 포위 ──

	/** 여러 마리가 한 플레이어를 쫓을 때 플레이어 중심에서 이 거리의 자리로 나눠 다가간다. 공격 시작 거리 안쪽으로 둔다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="포위", meta=(DisplayName="포위 자리 거리", ClampMin="0.0", Units="cm"))
	float SurroundRadius = 150.0f;
	/** 플레이어와 이 거리보다 가까우면 자리 대신 곧장 붙는다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="포위", meta=(DisplayName="곧장 붙는 거리", ClampMin="0.0", Units="cm"))
	float SurroundEngageDistance = 500.0f;
	/** 다가오는 방향을 이 각도 안에서 나눈다. 360이면 사방을 둘러싼다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="포위", meta=(DisplayName="포위 최대 각도", ClampMin="0.0", ClampMax="360.0", Units="deg"))
	float SurroundMaxArcDegrees = 180.0f;
	/** 이웃한 자리 사이 최대 각도. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="포위", meta=(DisplayName="자리 사이 최대 각도", ClampMin="1.0", ClampMax="180.0", Units="deg"))
	float SurroundMaxStepDegrees = 45.0f;

	// ── 판단·성능 ──

	/** 좀비가 표적·단서를 다시 판단하는 간격. 짧을수록 반응이 빠르지만 좀비 수만큼 비용이 는다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="판단·성능", meta=(DisplayName="판단 간격", ClampMin="0.05", Units="s"))
	float DecisionRefreshInterval = 0.25f;
	/** 할 일이 없고 가장 가까운 플레이어가 이보다 멀면 '먼 좀비'로 보고 덜 자주 계산한다. 시야·놓치는 거리보다 크게 둔다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="판단·성능", meta=(DisplayName="먼 좀비 기준 거리", ClampMin="0.0", Units="cm"))
	float QuietDistance = 3000.0f;
	/** 먼 좀비의 판단 간격. 소리를 들으면 간격과 관계없이 바로 반응한다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="판단·성능", meta=(DisplayName="먼 좀비 판단 간격", ClampMin="0.05", Units="s"))
	float QuietDecisionRefreshInterval = 1.0f;
	/** 먼 좀비의 행동(StateTree: 배회) 갱신 간격. 0이면 매 프레임. 할 일이 생기면 바로 매 프레임으로 돌아간다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="판단·성능", meta=(DisplayName="먼 좀비 행동 갱신 간격", ClampMin="0.0", ClampMax="1.0", Units="s"))
	float QuietStateTreeTickInterval = 0.2f;
	/** 먼 좀비의 이동 계산 간격. 0이면 매 프레임. 크게 하면 멀리서 걷는 좀비가 끊겨 보일 수 있다(0.05 = 초당 20번). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="판단·성능", meta=(DisplayName="먼 좀비 이동 갱신 간격", ClampMin="0.0", ClampMax="0.2", Units="s"))
	float QuietMovementTickInterval = 0.05f;
	/** 플레이어 발소리(질주·달리기·걷기)를 확인하는 간격. 짧을수록 정확하지만 플레이어 수 × 좀비 수만큼 비용이 는다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="판단·성능", meta=(DisplayName="발소리 확인 간격", ClampMin="0.1", Units="s"))
	float FootstepCheckInterval = 0.5f;
	/**
	 * 화면 밖 좀비 중 내 캐릭터에서 이 거리 안인 것만 이동 애니메이션을 갱신한다(좀비 발소리가 들리게).
	 * 더 먼 화면 밖 좀비는 공격 동작만 갱신해 비용을 줄인다. 좀비 발소리가 들리는 거리(SC_Zombie_Footstep 감쇠 30m)보다
	 * 작게 하면 그 사이 발소리가 끊긴다.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="판단·성능", meta=(DisplayName="화면 밖 애니메이션 갱신 거리", ClampMin="0.0", Units="cm"))
	float OffscreenAnimationDistance = 3000.0f;
};
