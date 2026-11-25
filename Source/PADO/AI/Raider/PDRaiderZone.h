// 포함 기능
// - 약탈자 구역: 맵에 놓는 구역(반지름 + 경고대). 구역 안의 원거리 적을 약탈자로 등록한다
// - 구역 방어 적대 판정: 구역+경고대에 들어온 플레이어, 약탈자를 공격한 플레이어만 공격한다
// - 교전한 플레이어는 구역 밖이어도 유지 거리 안이면 계속 공격, 멀리 벗어난 뒤 일정 시간이 지나면 교전 해제
// - 교전이 없을 때: 구역 밖 조사 위치(마지막 본 곳·소리)를 지우고, 구역 밖에 나간 약탈자를 처음 자리로 돌려보낸다
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "GameFramework/GameplayMessageSubsystem.h"
#include "PDRaiderZone.generated.h"

class AController;
class APDRaiderTerritoryController;
class APDRangedEnemy;
class USphereComponent;
struct FPDNoiseMessage;

UCLASS()
class PADO_API APDRaiderZone : public AActor
{
	GENERATED_BODY()

public:
	APDRaiderZone();

	/**
	 * 약탈자 컨트롤러 BP의 IsHostile 덮어쓰기에서 부른다(서버).
	 * 컨트롤러의 폰이 구역에 등록된 약탈자면 구역 규칙으로, 아니면 기본 규칙(플레이어가 조종하는 폰)으로 판정한다.
	 */
	UFUNCTION(BlueprintCallable, Category="PADO|Raider")
	static bool IsHostileForRaider(AController* Controller, AActor* Candidate);

	/** 폰이 등록된 구역. 없으면 null. */
	static APDRaiderZone* FindZoneForPawn(const APawn* Pawn);

	/** 서버: 구역 규칙으로 Candidate를 공격해도 되는지. 구역+경고대 안이면 교전 대상으로 기록한다. */
	bool CheckHostile(const AActor& Candidate);
	/** 서버: Candidate를 구역 전체의 교전 대상으로 기록한다(약탈자를 공격했을 때). */
	void Engage(const AActor& Candidate);
	/** 외부 공격을 받은 약탈자 주변의 같은 구역 지원 인원에게 알린다. */
	void AlertNearbyRaiders(APawn& Shooter, const APDRangedEnemy& ThreatenedRaider) const;
	/** 구역 안에서 약탈자를 공격한 사수를 구역의 모든 약탈자에게 알린다(모두 인식하고 와서 공격). */
	void AlertAllRaiders(APawn& Shooter) const;
	/**
	 * 위협받은 약탈자가 부하를 부르는 보스이고 사수가 구역 밖 플레이어면, 보스가 외치고 구역 전원이 경계로 와서 응사한다.
	 * 불렀으면 true(근처만 부르는 기존 처리 대신).
	 */
	bool TryCallBossBackup(const APDRangedEnemy& ThreatenedRaider, APawn& Shooter) const;
	bool IsEngaged(const AActor& Candidate) const;
	/** 교전 기록이 있고 아직 유지 거리(구역 + EngageKeepDistance) 안이다. 구역 밖이어도 계속 공격하는 대상. */
	bool IsEngagedWithinKeepDistance(const AActor& Candidate) const;
	/**
	 * 같은 사수를 상대로 경계 방어 중인 약탈자들 사이에서 Raider의 자리 번호(사수 방향 기준 왼쪽부터)와 인원 수.
	 * 가장자리 위치를 나눠 뭉치지 않게 하는 데 쓴다.
	 */
	int32 GetBoundarySlot(const APawn& Raider, const APawn& Attacker, int32& OutCount) const;
	/** 교전 대상 중 하나라도 유지 거리 안에 있다(교전 진행 중). */
	bool HasActiveEngagement() const;
	bool HasRaider(const APawn* Pawn) const;
	bool GetHomeForPawn(const APawn* Pawn, FVector& OutHome) const;
	/** 구역 중심에서 수평 거리가 반지름 + Margin 안인지. */
	bool ContainsLocation(const FVector& Location, float Margin = 0.0f) const;
	float GetZoneRadius() const { return ZoneRadius; }

	/** 규칙: 이 거리(구역 중심에서 수평)면 새로 교전한다. */
	static bool ShouldEngageAt(float Distance, float InZoneRadius, float InWarningBand);
	/** 규칙: 교전 중인 대상을 이 거리에서 계속 공격한다. */
	static bool ShouldKeepAt(float Distance, float InZoneRadius, float InKeepDistance);

protected:
#if WITH_DEV_AUTOMATION_TESTS
	friend class FPDRaiderZoneTest;
	friend class FPDRaiderTerritoryTest;
	friend class FPDRaiderBoundaryTest;
#endif
	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	bool CheckHostileAt(const AActor& Candidate, double Now);
	void EngageAt(const AActor& Candidate, double Now);
	/** 유지 거리 밖에서 해제 시간이 지난 교전 대상을 지운다. */
	void ExpireEngagements(double Now);
	/** 구역 안의 원거리 적을 약탈자로 등록한다(피격 알림 연결). */
	void RegisterRaidersInZone();

	UPROPERTY(VisibleAnywhere, Category="PADO|Raider|Zone")
	TObjectPtr<USphereComponent> Area;
	UPROPERTY(VisibleAnywhere, Category="PADO|Raider|Zone")
	TObjectPtr<USphereComponent> WarningArea;

	/** 약탈자가 지키는 범위(수평 반지름). 약탈자는 이 안에서만 움직인다. */
	UPROPERTY(EditAnywhere, Category="PADO|Raider|Zone", meta=(ClampMin="100.0", Units="cm"))
	float ZoneRadius = 4000.0f;
	/** 끄면 이 구역에 직접 지정된 약탈자만 등록한다. */
	UPROPERTY(EditInstanceOnly, Category="PADO|Raider|Zone")
	bool bRegisterRaidersByLocation = true;
	/** 기존 경고 사격 규칙의 경고대 폭. 영역 전용 컨트롤러는 ZoneRadius를 사용한다. */
	UPROPERTY(EditAnywhere, Category="PADO|Raider|Zone", meta=(ClampMin="0.0", Units="cm"))
	float WarningBand = 1500.0f;
	/** 외부 사격을 받은 약탈자 주변에서 지원에 합류하는 거리. 0이면 지원을 부르지 않는다. */
	UPROPERTY(EditAnywhere, Category="PADO|Raider|Zone", meta=(ClampMin="0.0", Units="cm"))
	float NearbySupportRadius = 1000.0f;

	/** 플레이어 총알이 맞은 지점이나 지나간 탄 경로에서 이 거리 안의 약탈자가 사수에게 반응한다(총의 퍼짐만큼 거리에 따라 넓어짐). */
	UPROPERTY(EditAnywhere, Category="PADO|Raider|Zone", meta=(ClampMin="0.0", Units="cm"))
	float NearImpactRange = 300.0f;
	/** 교전한 플레이어를 구역 밖에서도 계속 공격하는 거리(구역 가장자리에서 바깥으로). */
	UPROPERTY(EditAnywhere, Category="PADO|Raider|Zone", meta=(ClampMin="0.0", Units="cm"))
	float EngageKeepDistance = 3000.0f;
	/** 교전한 플레이어가 유지 거리 밖에 이만큼 머물면 교전을 푼다. */
	UPROPERTY(EditAnywhere, Category="PADO|Raider|Zone", meta=(ClampMin="0.0", Units="s"))
	float DisengageSeconds = 60.0f;
	/** 약탈자 등록·조사 위치 정리·교전 해제 확인 간격. */
	UPROPERTY(EditAnywhere, Category="PADO|Raider|Zone", meta=(ClampMin="0.05", Units="s"))
	float RefreshInterval = 0.25f;
	/** 교전이 없을 때 구역 가장자리에서 이만큼 더 나간 약탈자는 처음 자리로 돌려보낸다. */
	UPROPERTY(EditAnywhere, Category="PADO|Raider|Zone", meta=(ClampMin="0.0", Units="cm"))
	float ReturnMargin = 200.0f;
	/** 돌아가기 이동을 다시 지시하는 간격(다른 행동이 이동을 덮었을 때). */
	UPROPERTY(EditAnywhere, Category="PADO|Raider|Zone", meta=(ClampMin="0.5", Units="s"))
	float ReturnRetrySeconds = 2.0f;
	/** 처음 자리로 돌아갈 때 이 거리 안에 들어오면 도착으로 본다. */
	UPROPERTY(EditAnywhere, Category="PADO|Raider|Zone", meta=(ClampMin="5.0", Units="cm"))
	float ReturnAcceptanceRadius = 100.0f;

private:
	struct FRaiderEntry
	{
		TWeakObjectPtr<APDRangedEnemy> Raider;
		/** 등록할 때 선 자리(돌아갈 곳). */
		FVector Home = FVector::ZeroVector;
		double NextReturnTime = 0.0;
	};

	void Refresh();
	void HandleGunfire(FGameplayTag Channel, const FPDNoiseMessage& Message);
	void GatherNearbySupport(const APDRangedEnemy& ThreatenedRaider,
		TSet<APDRaiderTerritoryController*>& OutControllers) const;
	/** 약탈자가 구역 밖 위치를 조사하러 가지 않게 지운다. */
	void TrimInvestigation(const APDRangedEnemy& Raider) const;
	/** 구역 밖에 나간 약탈자를 처음 자리로 돌려보낸다. */
	void ReturnIfOutside(FRaiderEntry& Entry, double Now);
	UFUNCTION()
	void HandleRaiderDamaged(AActor* DamageSource, float AppliedDamage);

	/** 교전 대상 → 마지막으로 유지 거리 안에 있던 시각. */
	TMap<TWeakObjectPtr<const AActor>, double> Engaged;
	TArray<FRaiderEntry> Raiders;
	FTimerHandle RefreshTimer;
	FGameplayMessageListenerHandle GunfireListener;
};
