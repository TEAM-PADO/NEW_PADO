// 포함 기능
// - 엄폐(위협 쪽에서 가려지는 자리)에 있을 때 숨었다가 불규칙한 때에 내밀어 살피거나 쏘고 다시 숨는다
// - 내미는 방법은 낮은 엄폐면 일어서기, 벽 모서리면 왼쪽·오른쪽으로 한 걸음이다. 지난번과 다른 쪽을 더 자주 고른다
//   (기울이기 애니메이션이 없어서 일어서기·옆걸음으로 내민다)
// - 내민 사이에 맞으면 바로 숨고, 숨어 있는 동안 탄이 적으면 재장전한다
// - 아무것도 못 보고 몇 번 내밀었거나, 오래 머물렀거나, 내밀 때마다 맞거나, 숨은 자리가 드러나면(측면을 잡힘) 끝낸다
//   그 뒤는 다가가기·자리 바꾸기·기다리기 등을 판단이 고른다
#pragma once

#include "CoreMinimal.h"
#include "PDRangedTacticOption.h"
#include "AITypes.h"
#include "PDRangedTactic_CoverFight.generated.h"

UCLASS(meta=(DisplayName="CoverFight"))
class PADO_API UPDRangedTactic_CoverFight : public UPDRangedTacticOption
{
	GENERATED_BODY()
public:
	UPDRangedTactic_CoverFight();
	virtual float Score(const UPDAIUtilityBrainComponent& Brain) const override;
	virtual void Begin(UPDAIUtilityBrainComponent& Brain) override;
	virtual EPDAIOptionStatus Tick(UPDAIUtilityBrainComponent& Brain, float DeltaSeconds) override;
	virtual void End(UPDAIUtilityBrainComponent& Brain) override;

	/** 엄폐에 있고 보이지 않는 위협과 싸우는 중일 때의 점수. */
	UPROPERTY(EditAnywhere, Category="Cover Fight", meta=(ClampMin="0", ClampMax="1"))
	float BaseScore = 0.62f;
	/** 엄폐에 있고 위협이 보일 때(낮은 엄폐 너머로 보일 때 등)의 점수. */
	UPROPERTY(EditAnywhere, Category="Cover Fight", meta=(ClampMin="0", ClampMax="1"))
	float SpottedScore = 0.74f;
	/** 최근 3초 안에 총탄이 날아왔으면 더한다. */
	UPROPERTY(EditAnywhere, Category="Cover Fight", meta=(ClampMin="0", ClampMax="1"))
	float UnderFireBonus = 0.1f;
	/** 위협 정보가 이보다 오래됐으면 엄폐에 붙어 있지 않는다. */
	UPROPERTY(EditAnywhere, Category="Cover Fight", meta=(ClampMin="0", Units="s"))
	float StaleInfoSeconds = 15.0f;
	/**
	 * 위협이 보이지 않고 3초 넘게 총탄도 없으면, 마지막 정보 뒤 이 시간(시작~끝) 동안 점수를 QuietScoreScale배까지 낮춘다.
	 * 조용한데 같은 엄폐에서 계속 내밀기만 하지 않고 다가가기·측면이 이기게 한다.
	 */
	UPROPERTY(EditAnywhere, Category="Cover Fight", meta=(Units="s"))
	FVector2D QuietFadeSeconds = FVector2D(4.0, 12.0);
	UPROPERTY(EditAnywhere, Category="Cover Fight", meta=(ClampMin="0", ClampMax="1"))
	float QuietScoreScale = 0.5f;
	/** 숨어 있는 시간(최소~최대). */
	UPROPERTY(EditAnywhere, Category="Cover Fight", meta=(Units="s"))
	FVector2D HideSeconds = FVector2D(0.8, 2.4);
	/** 총탄이 날아오는 중에 숨어 있는 시간. */
	UPROPERTY(EditAnywhere, Category="Cover Fight", meta=(Units="s"))
	FVector2D HideSecondsUnderFire = FVector2D(1.6, 3.5);
	/** 내밀어 위협이 보이면 쏘며 머무는 시간. */
	UPROPERTY(EditAnywhere, Category="Cover Fight", meta=(Units="s"))
	FVector2D PeekFireSeconds = FVector2D(1.2, 2.4);
	/** 내밀어 아무것도 안 보이면 살피는 시간. */
	UPROPERTY(EditAnywhere, Category="Cover Fight", meta=(Units="s"))
	FVector2D PeekLookSeconds = FVector2D(0.7, 1.4);
	/** 아무것도 못 보고 이만큼(최소~최대) 내밀면 끝낸다. */
	UPROPERTY(EditAnywhere, Category="Cover Fight")
	FIntPoint EmptyPeeks = FIntPoint(1, 3);
	/** 한 엄폐에 머무는 최대 시간(최소~최대). */
	UPROPERTY(EditAnywhere, Category="Cover Fight", meta=(Units="s"))
	FVector2D MaxStaySeconds = FVector2D(8.0, 16.0);
	/** 내밀 때 이만큼 맞으면 이 엄폐를 버린다. */
	UPROPERTY(EditAnywhere, Category="Cover Fight", meta=(ClampMin="1"))
	int32 MaxHitsWhilePeeking = 2;
	/** 숨어 있을 때 탄창이 이 비율보다 적으면 재장전한다. */
	UPROPERTY(EditAnywhere, Category="Cover Fight", meta=(ClampMin="0", ClampMax="1"))
	float ReloadBelowRatio = 0.5f;
	/** 지난번에 내민 쪽의 가중치(다른 쪽은 1). */
	UPROPERTY(EditAnywhere, Category="Cover Fight", meta=(ClampMin="0", ClampMax="1"))
	float SameSideWeight = 0.35f;
	/** 숨은 자리가 이 시간 넘게 드러나 있으면 측면을 잡힌 것으로 보고 끝낸다. */
	UPROPERTY(EditAnywhere, Category="Cover Fight", meta=(ClampMin="0", Units="s"))
	float ExposedToleranceSeconds = 0.4f;

private:
	enum class EPhase : uint8 { Hide, Peek, Return };
	void StartHide(APDRangedEnemyController& AI, APDRangedEnemy& Body, bool bShort);
	bool StartPeek(APDRangedEnemyController& AI, APDRangedEnemy& Body);
	void StartReturn(APDRangedEnemyController& AI, APDRangedEnemy& Body);
	/** 엄폐 자리 근처(내민 자리 포함)에 있는가. */
	bool IsNearSpot(const APDRangedEnemy& Body) const;

	EPhase Phase = EPhase::Hide;
	FVector Spot = FVector::ZeroVector;
	PDRangedPositionQuery::FCoverInfo Cover;
	PDRangedPositionQuery::EPeek CurrentPeek = PDRangedPositionQuery::EPeek::Stand;
	PDRangedPositionQuery::EPeek LastPeek = PDRangedPositionQuery::EPeek::Stand;
	bool bHasLastPeek = false;
	bool bSawThreat = false;
	bool bReloadRequested = false;
	bool bAbandon = false;
	float PhaseRemaining = 0.0f;
	float PhaseElapsed = 0.0f;
	float StayRemaining = 0.0f;
	float ExposedSeconds = 0.0f;
	int32 EmptyPeekLimit = 3;
	int32 EmptyPeekCount = 0;
	int32 HitsWhilePeeking = 0;
	FAIRequestID MoveId = FAIRequestID::InvalidRequest;
};
