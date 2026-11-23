#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "PDAIWeaponControlComponent.generated.h"

class APDWorldItemActor;
class UPDWeaponMagazineComponent;
class UGameplayAbility;
DECLARE_MULTICAST_DELEGATE_OneParam(FPDAIReloadFinished, UPDWeaponMagazineComponent*);

/** EnsureLoaded 결과. 다음 사격 준비를 언제 다시 할지는 호출자가 정한다. */
enum class EPDAIWeaponReadiness : uint8
{
	/** 쏠 수 있다. 탄창이 없는 무기도 여기에 든다. */
	Ready,
	/** 공용 재장전이 진행 중이다. 끝나면 OnReloadFinished가 알린다. */
	Reloading,
	/** 든 무기가 없다. */
	NoWeapon,
	/** 재장전 요청이 거부됐거나(손이 막힘·다른 시간 행동) 탄약이 없어 채우지 못했다. 잠시 뒤 다시 확인한다. */
	ReloadRejected,
};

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
	/**
	 * 든 총기의 탄창이 비었으면 공용 재장전을 요청하고 완료를 지켜본다. 이미 진행 중이면 지켜보기만 한다.
	 * 탄이 남아 있으면 재장전하지 않는다(전술 재장전 없음). 재장전 몽타주가 없는 무기는 요청 안에서 채워져 Ready다.
	 * 다른 무기의 재장전을 지켜보던 중이면 그 구독을 끊고 지금 든 무기를 본다.
	 */
	EPDAIWeaponReadiness EnsureLoaded();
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
