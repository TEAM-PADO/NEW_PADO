// 포함 기능
// - 공원의 사냥꾼. 보스 공통 기반의 인원별 체력·피해 참여·사망·레이드 종료 처리 상속
// - 시작 인원 1~4명 최대 체력 1600/2720/3840/4960, 귀환 완료 후에도 남은 체력 유지
// - 레벨에 배치한 공원 구역 참조와 시작 위치·방향(대기·귀환 기준)
// - 전용 AIController 연결
// - 덫 투척 후보(레벨 배치 액터 목록)와 덫 관리 컴포넌트. 사망·귀환 완료·레이드 종료 시 덫·속박·덫 반응 사격 정리
#pragma once

#include "CoreMinimal.h"
#include "PADO/AI/Boss/PDBossCharacterBase.h"
#include "AbilitySystem/Interface/PDAimStateProvider.h"
#include "PDHunter.generated.h"

class APDBossArena;
class UPDAIEquipmentComponent;
class UPDHunterCombatComponent;
class UPDHunterTrapComponent;
class UPDAIWeaponControlComponent;

UCLASS()
class PADO_API APDHunter : public APDBossCharacterBase, public IPDAimStateProvider
{
	GENERATED_BODY()

public:
	explicit APDHunter(const FObjectInitializer& ObjectInitializer);
	UFUNCTION(BlueprintPure, Category="PADO|Boss|Hunter")
	UPDHunterCombatComponent* GetCombatComponent() const { return Combat; }
	UFUNCTION(BlueprintPure, Category="PADO|Boss|Hunter")
	UPDHunterTrapComponent* GetTrapComponent() const { return Traps; }
	virtual EPDAimState GetAimState() const override;


	UFUNCTION(BlueprintPure, Category="PADO|Boss|Hunter|Equipment")
	UPDAIEquipmentComponent* GetAIEquipmentComponent() const { return AIEquipment; }

	/** 공원 구역이 지정되지 않았으면 어느 위치도 공원 안으로 보지 않는다(BeginPlay에서 경고). */
	UFUNCTION(BlueprintPure, Category="PADO|Boss|Hunter")
	bool IsInsidePark(const FVector& Location) const;

	UFUNCTION(BlueprintPure, Category="PADO|Boss|Hunter")
	FVector GetHomeLocation() const { return HomeLocation; }

	FRotator GetHomeRotation() const { return HomeRotation; }

protected:
#if WITH_DEV_AUTOMATION_TESTS
	friend class FPDHunterBehaviorTest;
	friend class FPDHunterSightBoundaryTest;
	friend class FPDHunterMoveRecoveryTest;
	friend class FPDHunterStateTreeTransitionTest;
	friend class FPDHunterTargetPriorityTest;
	friend class FPDHunterSearchSweepTest;
#endif
	virtual void BeginPlay() override;
	virtual void PossessedBy(AController* NewController) override;
	virtual void StopBossActions_Implementation() override;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="PADO|Boss|Hunter") TObjectPtr<UPDHunterCombatComponent> Combat;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="PADO|Boss|Hunter") TObjectPtr<UPDAIWeaponControlComponent> WeaponControl;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="PADO|Boss|Hunter") TObjectPtr<UPDHunterTrapComponent> Traps;

	/** 공용 인벤토리에 무기·방어구·시작 물품 프리셋을 적용한다. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="PADO|Boss|Hunter|Equipment")
	TObjectPtr<UPDAIEquipmentComponent> AIEquipment;

	/** 레벨에 배치한 공원 구역. 전투 전 발견 판정과 대기 중 순찰 범위에 쓴다. 전투 중 추격은 공원 밖까지 이어진다. */
	UPROPERTY(EditInstanceOnly, BlueprintReadOnly, Category="PADO|Boss|Hunter")
	TObjectPtr<APDBossArena> Park;


private:
	FVector HomeLocation = FVector::ZeroVector;
	FRotator HomeRotation = FRotator::ZeroRotator;
};
