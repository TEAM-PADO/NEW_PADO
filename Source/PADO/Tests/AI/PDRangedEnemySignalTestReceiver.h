#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "PDRangedEnemySignalTestReceiver.generated.h"

/** 실제 BlueprintAssignable 피해·사망 알림을 관찰한다. */
UCLASS()
class UPDRangedEnemySignalTestReceiver : public UObject
{
	GENERATED_BODY()
public:
	int32 DamageCount = 0;
	int32 DeathCount = 0;
	float LastDamage = 0.0f;
	TWeakObjectPtr<AActor> DamageSource;
	TWeakObjectPtr<AActor> Killer;

	UFUNCTION()
	void HandleDamage(AActor* Source, float Damage)
	{
		++DamageCount;
		LastDamage = Damage;
		DamageSource = Source;
	}
	UFUNCTION()
	void HandleDeath(AActor* Source)
	{
		++DeathCount;
		Killer = Source;
	}
};
