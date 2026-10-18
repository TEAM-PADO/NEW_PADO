// 포함 기능
// - 기존 보스 공통 기반의 체력·피해 참여·사망 처리 상속
// - BigOne 전용 AIController 연결
// - 레벨에 배치한 활동 구역 참조와 중앙 복귀 위치
// - 첫 유효 피격 기상과 복귀 중 피격 시 전투 재개
#pragma once

#include "CoreMinimal.h"
#include "PADO/AI/Boss/PDBossCharacterBase.h"
#include "PDBigOne.generated.h"

class APDBossArena;
struct FGameplayEffectSpec;

/** BigOne의 몸체. 공격은 이후 단계에서 추가한다. */
UCLASS()
class PADO_API APDBigOne : public APDBossCharacterBase
{
	GENERATED_BODY()

public:
	explicit APDBigOne(const FObjectInitializer& ObjectInitializer);

	UFUNCTION(BlueprintPure, Category="PADO|Boss|Arena")
	bool IsInsideArena(const FVector& Location) const;

	UFUNCTION(BlueprintPure, Category="PADO|Boss|Arena")
	FVector GetHomeLocation() const { return HomeLocation; }

	float GetHomeAcceptanceRadius() const { return HomeAcceptanceRadius; }

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	/** 레벨에 배치한 활동 구역을 보스 인스턴스마다 지정한다. */
	UPROPERTY(EditInstanceOnly, BlueprintReadOnly, Category="PADO|Boss|Arena")
	TObjectPtr<APDBossArena> Arena;

	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Arena", meta=(ClampMin="10.0"))
	float HomeAcceptanceRadius = 150.0f;

private:
	void HandleDamaged(AActor* DamageInstigator, AActor* EffectCauser,
		const FGameplayEffectSpec& EffectSpec, float Damage, float OldHealth, float NewHealth);

	FVector HomeLocation = FVector::ZeroVector;
	FDelegateHandle DamagedHandle;
};
