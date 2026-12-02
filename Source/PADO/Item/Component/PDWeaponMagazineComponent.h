#pragma once

#include "CoreMinimal.h"
#include "ActiveGameplayEffectHandle.h"
#include "Components/ActorComponent.h"
#include "GameplayAbilitySpecHandle.h"
#include "GameplayTagContainer.h"
#include "PDWeaponMagazineComponent.generated.h"

class UAnimInstance;
class UAnimMontage;
class USkeletalMeshComponent;
class UPDAbilitySystemComponent;
class UPDInventoryComponent;
class UPDItemDefinition;
class UPDItemAmmoTrait;
class UPDItemMagazineTrait;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(
	FPDWeaponMagazineChangedSignature,
	int32,
	CurrentMagazineAmmo,
	int32,
	MagazineCapacity);

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(
	FPDWeaponReloadStateChangedSignature,
	bool,
	bIsReloading,
	float,
	ReloadEndServerTime);

/** 단계식 장전의 지금 단계다(정조준 §24). 몽타주 장전은 None으로 남는다. */
UENUM()
enum class EPDReloadPhase : uint8
{
	None,
	Start,      // 한 발씩 장전 시작
	Loop,       // 한 발 넣는 중
	End,        // 다 넣은 뒤(펌프 등)
	Finish      // 빈 탄창 장전 뒤 마무리(노리쇠 등)
};

/**
 * Fire Action의 발 하나를 가리킨다. 발 번호는 Ability Spec마다 따로 세므로 Spec과
 * 함께 있어야 다른 줍기(다른 Spec)의 발과 섞이지 않는다.
 */
USTRUCT()
struct PADO_API FPDMagazineShotMarkStruct
{
	GENERATED_BODY()

	UPROPERTY()
	FGameplayAbilitySpecHandle AbilityHandle;

	UPROPERTY()
	int32 ShotIndex = 0;
};

/** 탄창 기능이 활성화된 Item Actor의 서버 권한 런타임 상태다. */
UCLASS(BlueprintType, ClassGroup = (PD), meta = (BlueprintSpawnableComponent))
class PADO_API UPDWeaponMagazineComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UPDWeaponMagazineComponent();

	/** Definition 교체 시에는 ResetToFull을 사용하고, BeginPlay 재진입은 상태를 보존한다. */
	bool InitializeMagazine(bool bResetToFull);

	/**
	 * 아이템 인스턴스에 저장된 장전 탄 수와 탄종으로 탄창을 맞춘다. 인벤토리에서 바닥으로
	 * 나온 무기처럼 이미 쓰던 무기를 다시 만들 때 쓴다. 용량을 넘거나 탄창이 없는 아이템에
	 * 탄이 있거나, 규격이 없는 탄창에 탄종이 있으면 거부한다.
	 */
	bool InitializeMagazineWithAmmo(int32 LoadedAmmo, FGameplayTag LoadedAmmoItemIdToSet);

	/** 장전된 탄종이다. 한 번도 장전하지 않았으면 비어 있다. 서버와 든 사람만 안다. */
	UFUNCTION(BlueprintPure, Category = "PD|Item|Weapon")
	FGameplayTag GetLoadedAmmoItemId() const { return LoadedAmmoItemId; }

	/** 현재 장전 탄종의 피해 배율이다. 탄종을 쓰지 않는 기존 무기는 1배다. */
	UFUNCTION(BlueprintPure, Category = "PD|Item|Weapon")
	float GetLoadedAmmoDamageMultiplier() const;

	/** 현재 장전 탄종의 관통력이다. 탄종을 쓰지 않는 기존 무기는 0이다. */
	UFUNCTION(BlueprintPure, Category = "PD|Item|Weapon")
	int32 GetLoadedAmmoPenetration() const;

	/** 재장전 시간이다. 몽타주 충전 시각 ÷ ReloadSpeed를 든 사람 기준 사용자 값 규칙(Value.ReloadTime)으로 보정한다. */
	float ResolveReloadDuration(const UPDItemMagazineTrait& MagazineTrait) const;

	/**
	 * 복제된 상태만으로 판정한다. 서버와 소유 클라이언트가 같은 함수를 본다.
	 *
	 * 예측에는 클라이언트도 같은 판정이 필요하다. 조건을 따로 적으면 반드시
	 * 어긋나므로 판정은 여기 한 곳에만 둔다. 소유 클라이언트는 예측 탄약과
	 * 보내 둔 재장전 요청까지 본다.
	 */
	UFUNCTION(BlueprintPure, Category = "PD|Item|Weapon")
	bool CanConsumeRoundWithReplicatedState() const;

	/**
	 * 소유 클라이언트가 Fire Action을 시작했다. 이 Spec의 발 번호를 이어서 센다.
	 * 이전 줍기에서 남은 기록이 새 발의 예측을 흐리지 않게 한다.
	 */
	void BeginLocalShotSession(
		FGameplayAbilitySpecHandle AbilityHandle,
		int32 LastShotIndex);

	/** 무기를 놓았다. 서버가 버린 발까지 모두 잊고 복제된 탄약을 그대로 본다. */
	void EndLocalShotSession(FGameplayAbilitySpecHandle AbilityHandle);

	/**
	 * 소유 클라이언트가 방금 쏜 발이다. 서버가 처리할 때까지 그만큼 탄약을 빼고
	 * 보여 주고 판정한다.
	 */
	void RecordLocalShot(FGameplayAbilitySpecHandle AbilityHandle, int32 ShotIndex);

	/**
	 * 서버가 발 기록 하나를 처리했다. 탄약을 썼는지와 무관하게 기록한다. 탄약과
	 * 같은 갱신으로 소유자에게 복제된다.
	 */
	void RecordProcessedShot(FGameplayAbilitySpecHandle AbilityHandle, int32 ShotIndex);

	/** 쏘고 서버가 아직 처리하지 않은 자기 발 수다. 서버에서는 언제나 0이다. */
	int32 GetUnprocessedLocalShotCount() const;

	/**
	 * 재장전을 요청할 수 있는가. 이미 요청했거나 넣을 탄종이 없으면(R은 지금 탄종이 가득이거나
	 * 떨어졌을 때) 아니다. 탄종을 고르면(수동 교체) 그 탄종을 넣을 수 있는지 본다.
	 */
	bool CanRequestReload(FGameplayTag RequestedAmmoItemId = FGameplayTag()) const;

	/**
	 * 재장전을 요청했다. 서버의 재장전 상태가 오거나 거부될 때까지 발사를 막는다.
	 * 쏘던 중이어도 이 순간 스스로 멈춘다.
	 */
	void MarkReloadRequested();

	void ClearReloadRequest();

	bool IsReloadRequested() const { return bReloadRequested; }

	bool CanConsumeRound(FString& OutError) const;

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "PD|Item|Weapon")
	bool TryConsumeRound();

	/** 지금 탄종으로 재장전한다(R). 한 번도 장전하지 않은 무기는 가진 탄종 중 앞 순서를 고른다. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "PD|Item|Weapon")
	bool TryStartReload();

	/**
	 * 고른 탄종으로 재장전한다. 비우면 TryStartReload와 같다. 다른 탄종이면 탄창이 가득이어도
	 * 바꾸고, 재장전 중이면 처음부터 다시 한다. 탄 정산은 재장전 완료 시점에만 한다.
	 */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "PD|Item|Weapon")
	bool TryStartReloadWithAmmo(FGameplayTag RequestedAmmoItemId);

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "PD|Item|Weapon")
	bool CancelReload();

	/**
	 * 재장전 몽타주의 Reload Complete 노티파이가 부른다. 서버에서만 유효하다.
	 * 몽타주가 없어 즉시 장전한 경우에는 거치지 않는다.
	 */
	bool NotifyReloadComplete();

	/**
	 * 이 머신이 보는 현재 탄약이다. 소유 클라이언트는 서버가 아직 처리하지 않은
	 * 자기 발만큼 뺀 예측 값을 본다. 서버에서는 실제 탄약이다.
	 */
	UFUNCTION(BlueprintPure, Category = "PD|Item|Weapon")
	int32 GetCurrentMagazineAmmo() const;

	UFUNCTION(BlueprintPure, Category = "PD|Item|Weapon")
	int32 GetMagazineCapacity() const;

	UFUNCTION(BlueprintPure, Category = "PD|Item|Weapon")
	bool IsReloading() const { return bIsReloading; }

	/** 한 발씩 장전 중인가(정조준 §24 B). 이때는 사격 입력으로 멈출 수 있다. */
	bool IsPerRoundReloading() const { return bIsReloading && (ReloadPhase == EPDReloadPhase::Start || ReloadPhase == EPDReloadPhase::Loop); }

	UFUNCTION(BlueprintPure, Category = "PD|Item|Weapon")
	float GetReloadEndServerTime() const { return ReloadEndServerTime; }

	UFUNCTION(BlueprintPure, Category = "PD|Item|Weapon")
	float GetReloadRemainingTime() const;

	UPROPERTY(BlueprintAssignable, Category = "PD|Item|Weapon")
	FPDWeaponMagazineChangedSignature OnMagazineChanged;

	UPROPERTY(BlueprintAssignable, Category = "PD|Item|Weapon")
	FPDWeaponReloadStateChangedSignature OnReloadStateChanged;

protected:
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void GetLifetimeReplicatedProps(
		TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	UFUNCTION()
	void OnRep_CurrentMagazineAmmo();

	UFUNCTION()
	void OnRep_ReloadState();

	UFUNCTION()
	void OnRep_ProcessedShot();

	UFUNCTION()
	void OnRep_ReloadAnswer();

	UFUNCTION()
	void OnRep_ReloadPhase();

	/** 몽타주가 끝나거나 끊겼을 때 재장전 상태를 정리한다. */
	void OnReloadMontageEnded(UAnimMontage* Montage, bool bInterrupted);

private:
	/** 탄창 Trait이 없으면 nullptr. Definition 교체를 따라가야 해서 매번 조회한다. */
	const UPDItemMagazineTrait* ResolveMagazineTrait() const;

	/** 장전된 탄종의 Ammo Trait이다. 장전하지 않았거나 이 탄창 규격이 아니면 nullptr. */
	const UPDItemAmmoTrait* ResolveLoadedAmmoTrait() const;

	/** LoadedAmmo가 있으면 그 값과 탄종으로, 없으면 bResetToFull 규칙으로 탄창을 맞춘다. */
	bool SetUpMagazine(bool bResetToFull, TOptional<int32> LoadedAmmo, FGameplayTag LoadedKind);

	/** 이 무기를 든 플레이어의 인벤토리다. 인벤토리가 없는 Holder(AI 등)면 null이다. */
	UPDInventoryComponent* ResolveHolderInventory() const;

	/** 이 무기를 든 몸의 ASC다. 시간 행동 상태를 붙이고 본다. 없으면 null이다. */
	UPDAbilitySystemComponent* ResolveHolderAbilitySystem() const;

	/** 몽타주 재장전 동안 Holder에 붙인 시간 행동 상태를 뗀다. 서버 전용이다. */
	void EndReloadTimedState();

	/**
	 * 재장전으로 넣을 탄종을 정한다. 넣을 수 없으면 false다. 인벤토리 탄을 쓰지 않는
	 * 탄창(규격 없음, 인벤토리 없는 Holder)은 탄종 교체 없이 덜 찼을 때만 채운다.
	 */
	bool ResolveReloadTarget(
		FGameplayTag RequestedAmmoItemId,
		int32 Ammo,
		FGameplayTag& OutTargetAmmoItemId) const;

	/** 재장전 완료 시 탄창을 채운다. 인벤토리 탄을 쓰면 인벤토리와 정산한다. */
	void FillMagazine(FGameplayTag TargetAmmoItemId);

	float GetSynchronizedWorldTime() const;

	/** Holder 캐릭터의 AnimInstance다. 몽타주를 재생할 수 없으면 nullptr. */
	UAnimInstance* ResolveHolderAnimInstance() const;
	bool PlayReloadMontage();
	void StopReloadMontage();

	// 단계식 장전(정조준 §24): 서버가 단계를 정하고 타이머로 넘긴다. 클라이언트는 복제된 단계로 같은 동작을 재생한다.
	bool CanLoadOneRound(FGameplayTag TargetAmmoItemId) const;
	bool LoadOneRound(FGameplayTag TargetAmmoItemId);
	void SetReloadPhase(EPDReloadPhase NewPhase);
	void AdvanceReloadPhase();
	void FinishPhasedReload();
	float GetReloadPhaseSeconds(EPDReloadPhase Phase) const;
	void PlayReloadPhaseVisuals();
	void StopReloadPhaseVisuals();

	void CompleteReload();

	/** 서버가 재장전 요청에 답했으면(몽타주 시작 또는 즉시 장전) 보내 둔 요청을 푼다. */
	void ResolveReloadRequest();

	void BroadcastMagazineChanged();
	void BroadcastReloadStateChanged();
	void ForceOwnerNetUpdate() const;

	UPROPERTY(ReplicatedUsing = OnRep_CurrentMagazineAmmo)
	int32 CurrentMagazineAmmo = 0;

	/** 장전된 탄종이다. 탄약과 같이 든 사람에게만 복제한다. */
	UPROPERTY(ReplicatedUsing = OnRep_CurrentMagazineAmmo)
	FGameplayTag LoadedAmmoItemId;

	/**
	 * 몽타주 없이 바로 끝난 재장전마다 1씩 늘린다. 재장전 상태 복제가 없는 즉시 장전의
	 * 답이다. 탄약과 같은 갱신으로 소유자에게 도착한다. 일부만 채워져도 답이 된다.
	 */
	UPROPERTY(ReplicatedUsing = OnRep_ReloadAnswer)
	uint8 ReloadAnswerCounter = 0;

	/** 진행 중인 재장전이 넣을 탄종이다. 서버 전용이다. */
	FGameplayTag PendingReloadAmmoItemId;

	/** 몽타주 재장전 동안 Holder ASC에 붙인 시간 행동 상태다. 서버 전용이다. */
	FActiveGameplayEffectHandle ReloadTimedStateHandle;

	UPROPERTY(ReplicatedUsing = OnRep_ReloadState)
	bool bIsReloading = false;

	UPROPERTY(ReplicatedUsing = OnRep_ReloadState)
	float ReloadEndServerTime = 0.0f;

	/** 이번 재장전이 빈 탄창에서 시작했다(정조준 §20 C). 탄 수는 소유자에게만 가므로 관찰자 연출용으로 따로 보낸다. */
	UPROPERTY(Replicated)
	bool bReloadFromEmpty = false;

	/** 단계식 장전의 지금 단계와 바뀐 횟수(한 발마다 같은 단계를 다시 재생하려고 센다). */
	UPROPERTY(ReplicatedUsing = OnRep_ReloadPhase)
	EPDReloadPhase ReloadPhase = EPDReloadPhase::None;

	UPROPERTY(ReplicatedUsing = OnRep_ReloadPhase)
	uint8 ReloadPhaseSerial = 0;

	FTimerHandle ReloadPhaseTimer;

	/**
	 * 취소될 때만 증가한다. 정상 완료와 취소를 구분하려고 둔다. 완료는
	 * 노티파이 시점이라 몽타주가 아직 남아 있고, 그때 멈추면 클라이언트에서
	 * 재장전 동작이 중간에 잘린다.
	 */
	UPROPERTY(ReplicatedUsing = OnRep_ReloadState)
	uint8 ReloadCancelCounter = 0;

	/**
	 * 서버가 마지막으로 처리한 발이다. 탄약과 같은 객체의 속성이라 같은 갱신으로
	 * 소유자에게 함께 도착한다. 소유 클라이언트는 이것으로 미처리 발을 센다.
	 */
	UPROPERTY(ReplicatedUsing = OnRep_ProcessedShot)
	FPDMagazineShotMarkStruct ProcessedShot;

	/** 이 머신이 마지막으로 쏜 발이다. 소유 클라이언트에서만 쓰며 복제하지 않는다. */
	FPDMagazineShotMarkStruct LocalShot;

	/** 재장전을 요청하고 서버의 답을 기다리는 중인가. 복제하지 않는다. */
	bool bReloadRequested = false;

	bool bMagazineInitialized = false;
	TWeakObjectPtr<const UPDItemDefinition> InitializedDefinition;

	/** 재생 중인 재장전 몽타주다. 취소할 때 같은 몽타주만 멈추려고 들고 있다. */
	TWeakObjectPtr<UAnimMontage> ActiveReloadMontage;

	/** 장전 총 동작을 재생 중인 총 메시(끊길 때 되돌림, §12 1-B). */
	TWeakObjectPtr<USkeletalMeshComponent> ActiveReloadItemMesh;

	/** 이 인스턴스가 마지막으로 반영한 취소 카운터다. */
	uint8 ObservedReloadCancelCounter = 0;

	/** 이 인스턴스가 마지막으로 반영한 즉시 장전 답 카운터다. */
	uint8 ObservedReloadAnswerCounter = 0;
};
