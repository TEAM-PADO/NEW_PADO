// 포함 기능
// - 원거리 적의 판단 컴포넌트: 행동 후보(순찰, 경계, 교전, 자리 바꾸기, 사라진 자리 겨누기, 사선에서 벗어나기, 엄폐 사격,
//   엄폐를 끼고 다가가기·측면·물러나기, 보이는 자리에서 기다리기, 동료가 다가갈 때 제압 사격, 옆에서 쏜 위협 돌아보기, 조용할 때 다른 위협 확인, 확인하러 가기, 경계 유지)를
//   기본으로 만든다
// - 후보마다 개별 속성이라 컨트롤러 BP의 Brain 컴포넌트에서 후보별 점수·시간 값을 조절한다. 새 후보를 추가해도 BP에 그대로 들어간다
#pragma once

#include "CoreMinimal.h"
#include "PADO/AI/Components/PDAIUtilityBrainComponent.h"
#include "PDRangedBrainComponent.generated.h"

class UPDRangedTactic_Advance;
class UPDRangedTactic_Alert;
class UPDRangedTactic_Ambush;
class UPDRangedTactic_CheckOther;
class UPDRangedTactic_CoverFight;
class UPDRangedTactic_Engage;
class UPDRangedTactic_Evade;
class UPDRangedTactic_Guard;
class UPDRangedTactic_HoldAngle;
class UPDRangedTactic_Investigate;
class UPDRangedTactic_Patrol;
class UPDRangedTactic_Reposition;
class UPDRangedTactic_Suppress;
class UPDRangedTactic_TurnToShooter;

UCLASS(ClassGroup=(PD))
class PADO_API UPDRangedBrainComponent : public UPDAIUtilityBrainComponent
{
	GENERATED_BODY()
public:
	UPDRangedBrainComponent();

protected:
	virtual void GatherOptions(TArray<TObjectPtr<UPDAIUtilityOption>>& OutOptions) const override;

	UPROPERTY(VisibleAnywhere, Instanced, Category="Tactics") TObjectPtr<UPDRangedTactic_Patrol> Patrol;
	UPROPERTY(VisibleAnywhere, Instanced, Category="Tactics") TObjectPtr<UPDRangedTactic_Alert> Alert;
	UPROPERTY(VisibleAnywhere, Instanced, Category="Tactics") TObjectPtr<UPDRangedTactic_Engage> Engage;
	UPROPERTY(VisibleAnywhere, Instanced, Category="Tactics") TObjectPtr<UPDRangedTactic_Reposition> Reposition;
	UPROPERTY(VisibleAnywhere, Instanced, Category="Tactics") TObjectPtr<UPDRangedTactic_HoldAngle> HoldAngle;
	UPROPERTY(VisibleAnywhere, Instanced, Category="Tactics") TObjectPtr<UPDRangedTactic_Evade> Evade;
	UPROPERTY(VisibleAnywhere, Instanced, Category="Tactics") TObjectPtr<UPDRangedTactic_Investigate> Investigate;
	UPROPERTY(VisibleAnywhere, Instanced, Category="Tactics") TObjectPtr<UPDRangedTactic_Guard> Guard;
	UPROPERTY(VisibleAnywhere, Instanced, Category="Tactics") TObjectPtr<UPDRangedTactic_CoverFight> CoverFight;
	UPROPERTY(VisibleAnywhere, Instanced, Category="Tactics") TObjectPtr<UPDRangedTactic_Advance> Advance;
	UPROPERTY(VisibleAnywhere, Instanced, Category="Tactics") TObjectPtr<UPDRangedTactic_Ambush> Ambush;
	UPROPERTY(VisibleAnywhere, Instanced, Category="Tactics") TObjectPtr<UPDRangedTactic_Suppress> Suppress;
	UPROPERTY(VisibleAnywhere, Instanced, Category="Tactics") TObjectPtr<UPDRangedTactic_TurnToShooter> TurnToShooter;
	UPROPERTY(VisibleAnywhere, Instanced, Category="Tactics") TObjectPtr<UPDRangedTactic_CheckOther> CheckOther;
};
