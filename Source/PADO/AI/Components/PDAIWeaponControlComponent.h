#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "PDAIWeaponControlComponent.generated.h"

class APDWorldItemActor;
class UPDWeaponMagazineComponent;
class UGameplayAbility;
DECLARE_MULTICAST_DELEGATE_OneParam(FPDAIReloadFinished, UPDWeaponMagazineComponent*);

/** AI가 공용 HeldItem 총기를 조작하는 단일 진입점. 공격 순서와 조준 규칙은 소유하지 않는다. */
UCLASS(ClassGroup=(PD), meta=(BlueprintSpawnableComponent))
class PADO_API UPDAIWeaponControlComponent : public UActorComponent
{
	GENERATED_BODY()
public:
	APDWorldItemActor* GetHeldWeapon() const;
	UPDWeaponMagazineComponent* GetHeldMagazine() const;
	bool PressTrigger();
	void ReleaseTrigger();
	bool TryReload();
	bool WatchReload(UPDWeaponMagazineComponent& Magazine);
	void StopWatchingReload();
	UPDWeaponMagazineComponent* GetWatchedMagazine() const { return WatchedMagazine.Get(); }
	FPDAIReloadFinished OnReloadFinished;
	void GrantAttackAbility(TSubclassOf<UGameplayAbility> AbilityClass);
	bool ActivateAttackAbility(TSubclassOf<UGameplayAbility> AbilityClass);
	void CancelAttackAbility(TSubclassOf<UGameplayAbility> AbilityClass);
protected:
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
private:
	UFUNCTION()
	void HandleReloadStateChanged(bool bIsReloading, float ReloadEndServerTime);
	TWeakObjectPtr<UPDWeaponMagazineComponent> WatchedMagazine;
};
