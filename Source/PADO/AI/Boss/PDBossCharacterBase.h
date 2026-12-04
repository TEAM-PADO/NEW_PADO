// 포함 기능
// - 보스 전투 생명 주기와 레이드 종료 시 행동 정리
// - 레이드 시작 인원에 따른 최대 체력 설정
// - 현재 전투의 플레이어별 실제 피해 참여 기록과 사망 결과
#pragma once

#include "CoreMinimal.h"
#include "PADO/AI/PDAICharacterBase.h"
#include "PADO/Character/Enum/PDLifeState.h"
#include "PDBossCharacterBase.generated.h"

class APlayerState;
class APDBossCharacterBase;
struct FPDDamageEvent;

UENUM(BlueprintType)
enum class EPDBossEncounterPhase : uint8
{
	Dormant,
	Engaged,
	Returning,
	Dead,
	RaidEnded
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FPDBossDiedSignature, APDBossCharacterBase*, Boss);

/** 보스 종류와 무관한 서버 전투 결과만 소유한다. 공격 패턴과 복귀 조건은 파생 클래스가 정한다. */
UCLASS(Abstract)
class PADO_API APDBossCharacterBase : public APDAICharacterBase
{
	GENERATED_BODY()

public:
	explicit APDBossCharacterBase(const FObjectInitializer& ObjectInitializer);

	/** 레이드 시작 시 서버에서 한 번 호출한다. 중도 인원 변동으로 체력을 다시 계산하지 않는다. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="PADO|Boss")
	bool InitializeForRaid(int32 StartingPlayerCount);

	UFUNCTION(BlueprintPure, Category="PADO|Boss")
	EPDBossEncounterPhase GetEncounterPhase() const { return EncounterPhase; }

	UFUNCTION(BlueprintPure, Category="PADO|Boss")
	int32 GetStartingPlayerCount() const { return StartingPlayerCount; }

	/** 해당 전투에서 서버가 확정한 실제 체력 피해량. */
	float GetDamageContribution(const APlayerState* Contributor) const;
	void GetDamageContributors(TArray<APlayerState*>& OutPlayers) const;

	/** 파생 보스가 기상·교전·복귀를 시작할 때 호출한다. */
	bool SetEncounterPhase(EPDBossEncounterPhase NewPhase);

	/** 거점 복귀를 마친 뒤에만 호출한다. 설정에 따라 체력을 회복하고 이번 전투 참여 기록을 초기화한다. */
	bool ResetEncounterAtHome();

	/** 레이드 종료 시 서버에서 호출한다. */
	void EndBossRaid();

	/** 이 보스 처치가 레이드 클리어(생존 참가자 전원 정상 탈출)로 이어지는지. */
	UFUNCTION(BlueprintPure, Category="PADO|Boss|Raid")
	bool EndsRaidOnDeath() const { return bEndsRaidOnDeath; }

	UPROPERTY(BlueprintAssignable, Category="PADO|Boss")
	FPDBossDiedSignature OnBossDied;

	/**
	 * 최종 보스 처치가 엔딩 영상으로 바로 이어지면 사망 모션·래그돌을 재생하지 않는다(영상이 사망 연출을 대신함).
	 * 서버는 RaidGameMode의 결정을 따르고, 클라이언트는 엔딩 RPC보다 사망 복제가 먼저 와도 모션이 보이지 않게
	 * 같은 설정·레이드 상태로 판단한다.
	 */
	virtual bool ShouldSkipDeathPresentation() const override;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	/** 파생 클래스 또는 Blueprint에서 공격·타이머·예고 표시를 정리한다. 서버에서 호출된다. */
	UFUNCTION(BlueprintNativeEvent, Category="PADO|Boss")
	void StopBossActions();
	virtual void StopBossActions_Implementation() {}

	UFUNCTION(BlueprintImplementableEvent, Category="PADO|Boss")
	void BP_EncounterPhaseChanged(EPDBossEncounterPhase PreviousPhase, EPDBossEncounterPhase NewPhase);

	/** 1~4인 시험값. 다른 보스는 Blueprint에서 각각 조절할 수 있다. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Health")
	TArray<float> MaxHealthByStartingPlayerCount = {1200.0f, 1800.0f, 2400.0f, 3000.0f};

	/** Armor grades applied with the raid health. 0 keeps the previous unarmored bosses. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Armor", meta=(ClampMin="0", ClampMax="3"))
	int32 HeadArmorGrade = 0;

	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Armor", meta=(ClampMin="0", ClampMax="3"))
	int32 BodyArmorGrade = 0;

	/** 거점 복귀 완료 시 최대 체력으로 회복한다. 기존 보스 동작을 기본값으로 유지한다. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Health")
	bool bRestoreHealthOnReturn = true;

	/** 처치 시 RaidGameMode가 보스 클리어 흐름(컷신 훅 → 생존자 정상 탈출)을 시작한다. 맵 최종 보스만 켠다. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Raid")
	bool bEndsRaidOnDeath = false;

private:
	void HandleDamaged(const FPDDamageEvent& Event);
	UFUNCTION()
	void HandleLifeStateChanged(EPDLifeState PreviousState, EPDLifeState NewState);
	void FinalizeDeath();
	UFUNCTION()
	void OnRep_EncounterPhase(EPDBossEncounterPhase PreviousPhase);
	void NotifyPhaseChanged(EPDBossEncounterPhase PreviousPhase);

	UPROPERTY(ReplicatedUsing=OnRep_EncounterPhase, VisibleInstanceOnly, Category="PADO|Boss")
	EPDBossEncounterPhase EncounterPhase = EPDBossEncounterPhase::Dormant;
	UPROPERTY(Replicated, VisibleInstanceOnly, Category="PADO|Boss")
	int32 StartingPlayerCount = 0;

	TMap<TWeakObjectPtr<APlayerState>, float> DamageContributions;
	FDelegateHandle DamagedHandle;
	bool bRaidInitialized = false;
	bool bDeathProcessed = false;
};
