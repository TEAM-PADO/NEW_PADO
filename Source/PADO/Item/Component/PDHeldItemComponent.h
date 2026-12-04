#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Engine/EngineTypes.h"
#include "GameplayAbilitySpecHandle.h"
#include "PDHeldItemComponent.generated.h"

class APDWorldItemActor;
class UAnimInstance;
class UAnimMontage;
class UPDActionTargeting;
class UPDItemDefinition;
class UPDSingleActionDefinition;
class USceneComponent;

/**
 * 손에 들어온 아이템의 꺼내기다. 서버가 줍는 순간 정하고 HeldItem과 같은 갱신으로 보낸다.
 * 준비 시각은 서버가 Draw Trait의 몽타주에서 한 번 읽어 정하므로 클라이언트는 비교만 한다.
 */
USTRUCT()
struct FPDHeldItemDrawStruct
{
	GENERATED_BODY()

	/** 손에 든 서버 시각이다. 늦게 받은 머신이 꺼내기 몽타주를 그만큼 건너뛴다. */
	UPROPERTY()
	float StartServerTime = 0.0f;

	/** 쓸 수 있게 되는 서버 시각이다. Draw Trait이 없으면 StartServerTime과 같다. */
	UPROPERTY()
	float ReadyServerTime = 0.0f;
};

/** 자동 발사가 한 발 나갈 때마다 로컬에서 브로드캐스트한다. 반동·연출이 구독한다. */
DECLARE_MULTICAST_DELEGATE_OneParam(
	FPDHeldItemFiredSignature,
	APDWorldItemActor*);

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(
	FPDHeldItemChangedSignature,
	APDWorldItemActor*,
	NewHeldItem);

/** 한 Actor가 한 번에 하나의 월드 아이템만 들도록 보장하는 Holder 측 컴포넌트다. */
UCLASS(BlueprintType, ClassGroup = (PD), meta = (BlueprintSpawnableComponent))
class PADO_API UPDHeldItemComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UPDHeldItemComponent();

	/** 런타임에 기본 AttachmentComponent 설정을 덮어써야 할 때 사용한다. */
	bool ConfigureAttachment(
		USceneComponent* NewAttachmentComponent,
		FName NewHandSocketName);

	/** 입력 계층에서 호출한다. 서버가 컴포넌트 설정으로 Drop Transform을 계산한다. */
	UFUNCTION(BlueprintCallable, Category = "PD|Item")
	void TryDropHeldItem();

	/** 서버에서 교환 허용 여부를 검사하고 컴포넌트 설정으로 현재 아이템을 버린다. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "PD|Item")
	bool DropHeldItemUsingSettings(FVector AdditionalImpulse);

	/**
	 * 서버에서 줍기를 확정한다. 보유 상태, 대상 상태, 손 소켓을 본다.
	 * 장착칸 선택으로 손에 액터를 꺼낼 때도 쓴다. 바닥 줍기의 교환 허용 여부와
	 * 접근 조건은 상호작용 경로에서 검사한다.
	 */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "PD|Item")
	bool TryPickUp(APDWorldItemActor* Item);

	/** 지금 이 아이템을 집을 수 있는 상태인지다. 한 번에 하나만 들고, 손을 쓸 수 없으면 집지 않는다. */
	UFUNCTION(BlueprintPure, Category = "PD|Item")
	bool CanPickUpItem(const APDWorldItemActor* Item) const;

	/**
	 * Holder가 손을 쓸 수 없는 상태인가(State.HandsBlocked: 빈사·사망 등). 입력에서 온
	 * 재장전, 드롭, 줍기를 거부한다. 늦게 도착한 요청도 손을 쓰지 않게 한다.
	 */
	UFUNCTION(BlueprintPure, Category = "PD|Item")
	bool AreHandsBlocked() const;

	/**
	 * 손에 든 이 아이템을 지금 쓸 수 있는가. 손에 들었고(Held) 꺼내기가 끝났을 때다.
	 * 사격·사용 행동·재장전이 시작할 때 본다. 아이템 전환과 줍기는 막지 않는다.
	 */
	bool IsReadyToUse(const APDWorldItemActor* Item) const;

	/** 총을 겨눌 공간이 벽에 막혔는가. 발사 직전과 포즈 갱신 때 같은 판정을 사용하며, 손/총의 현재 회전에 따라 차단이 풀리지 않는다. */
	UFUNCTION(BlueprintCallable, Category = "PD|Item|Weapon", meta = (DisplayName = "총구 공간 막힘 확인 (Is Fire Obstructed)"))
	bool IsFireObstructed();

	/** 꺼내기 몽타주를 멈춘다. 준비 시각은 그대로다. 기절처럼 손을 쓸 수 없게 되면 모든 머신이 부른다. */
	void StopDrawPresentation();

	/** 몸 앞 바닥에 내려놓을 위치다. 손 아이템 드롭과 인벤토리 버리기가 같이 쓴다. */
	UFUNCTION(BlueprintPure, Category = "PD|Item|Drop")
	FTransform MakeDropTransform() const;

	/** 사망 시 소지품 해제 등 강제 내려놓기다. 일반 버리기는 DropHeldItemUsingSettings를 쓴다. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "PD|Item")
	bool DropHeldItem(
		const FTransform& DropTransform,
		FVector DropImpulse = FVector::ZeroVector);

	/**
	 * 손에 든 아이템을 바닥에 놓지 않고 없앤다. 서버 전용이다. Ability 회수와 장착칸·퀵슬롯 알림 같은
	 * 손 비우기 처리를 액터를 없애기 전에 바로 끝내므로, EndPlay가 언제 불리든 상태가 같다.
	 * 장착 무기를 넣거나 퀵슬롯 아이템을 치울 때 쓴다. 없앴으면 true다.
	 */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "PD|Item")
	bool DestroyHeldItem();

	UFUNCTION(BlueprintCallable, Category = "PD|Item")
	bool PressHeldItemUse();

	UFUNCTION(BlueprintCallable, Category = "PD|Item")
	bool ReleaseHeldItemUse();

	/**
	 * 이 머신에서 한 발이 실제로 나간 순간 발생한다. 서버 확정을 기다리지 않는다.
	 *
	 * Single Action은 Press로 활성화된 순간이 한 발이다. Fire Action은 Press가
	 * 발이 아니므로 Action이 발마다 NotifyLocalShotFired로 알린다.
	 */
	FPDHeldItemFiredSignature OnLocalShotFired;

	/** 발을 쏜 Action이 부른다. 반동처럼 발마다 반응하는 쪽이 OnLocalShotFired로 받는다. */
	void NotifyLocalShotFired(APDWorldItemActor* Item);

	/** 초탄 정확도 규칙이 켜진 플레이어의 현재 단일 탄환 발사 행동이다. */
	const class UPDFireActionDefinition* GetFirstShotAccuracyAction(const APDWorldItemActor* Item) const;
	float GetAccumulatedSpreadFraction(const APDWorldItemActor& Item) const;

	/**
	 * 로컬 입력 의도를 서버로 보내 현재 Reloadable Held Item의 재장전을 요청한다.
	 *
	 * 소유 클라이언트는 예측 탄약으로 재장전이 가능할 때만 보내고, 보낸 순간부터
	 * 서버의 답이 올 때까지 발사를 멈춘다.
	 */
	UFUNCTION(BlueprintCallable, Category = "PD|Item")
	bool TryReloadHeldItem();

	/**
	 * 고른 탄종으로 재장전을 요청한다(탄종 교체 목록에서 확정). 비우면 TryReloadHeldItem과 같다.
	 * 다른 탄종이면 탄창이 가득이어도 바꾸고, 재장전 중이면 처음부터 다시 한다.
	 */
	UFUNCTION(BlueprintCallable, Category = "PD|Item")
	bool TryReloadHeldItemWithAmmo(FGameplayTag AmmoItemId);

	/** 서버에서 현재 Held Item의 재장전을 취소한다. 진행 중이던 재장전이 있었으면 true다. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "PD|Item")
	bool CancelHeldItemReload();

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "PD|Item")
	bool UseHeldItemWithTarget(AActor* TargetActor);

	/**
	 * 손에 든 아이템을 화면 중앙 에임에 잡힌 동료에게 쓴다(회복품 우클릭). 사용 행동이
	 * 이벤트 대상을 받는 아이템일 때만 동작한다. 이 머신이 에임에 잡힌 동료 중 가장 가까운
	 * 사람을 고르고 서버가 다시 확인한다. 대상이 없으면 자신에게 쓰지 않고 false다.
	 */
	UFUNCTION(BlueprintCallable, Category = "PD|Item")
	bool TryUseHeldItemOnTeammate();

	/** 손에 든 아이템을 우클릭으로 동료에게 쓸 수 있는가. 사용 행동이 이벤트 대상을 받는 아이템(회복품)이다. */
	bool CanUseHeldItemOnTeammate() const { return ResolveTeammateTargeting() != nullptr; }

	/** 이 액터가 손 아이템을 받을 수 있는 동료인가. 살아 있는 다른 플레이어 캐릭터다. */
	UFUNCTION(BlueprintPure, Category = "PD|Item")
	bool IsUsableTeammate(const AActor* Candidate) const;

	UFUNCTION(BlueprintPure, Category = "PD|Item")
	APDWorldItemActor* GetHeldItem() const;

	UFUNCTION(BlueprintPure, Category = "PD|Item")
	bool HasHeldItem() const;

	/** 명시적 설정 또는 HandSocketName을 가진 Owner 컴포넌트를 반환한다. */
	UFUNCTION(BlueprintPure, Category = "PD|Item|Attachment")
	USceneComponent* GetAttachmentComponent() const;

	UFUNCTION(BlueprintPure, Category = "PD|Item|Attachment")
	FName GetHandSocketName() const;

	/**
	 * 아이템이 Presentation에서 소켓을 덮어썼으면 그 이름을, 아니면 HandSocketName을
	 * 반환한다. Definition이 없으면 언제나 HandSocketName이다.
	 */
	UFUNCTION(BlueprintPure, Category = "PD|Item|Attachment")
	FName ResolveHolderSocketName(const UPDItemDefinition* ItemDefinition) const;

	/** 아이템이 덮어쓴 소켓까지 반영해 부착 대상 컴포넌트를 찾는다. */
	UFUNCTION(BlueprintPure, Category = "PD|Item|Attachment")
	USceneComponent* GetAttachmentComponentForItem(
		const UPDItemDefinition* ItemDefinition) const;

	UPROPERTY(BlueprintAssignable, Category = "PD|Item")
	FPDHeldItemChangedSignature OnHeldItemChanged;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void GetLifetimeReplicatedProps(
		TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	UFUNCTION(Server, Reliable)
	void ServerDropHeldItem();

	UFUNCTION(Server, Reliable)
	void ServerReloadHeldItem(FGameplayTag AmmoItemId);

	/** 한 발씩 장전 중 사격 입력: 넣은 탄을 둔 채 장전을 멈춘다(정조준 §24 B). */
	UFUNCTION(Server, Reliable)
	void ServerInterruptPerRoundReload();

	/** 한 발씩 장전 중이고 탄이 있으면 멈춘다(서버는 바로, 클라이언트는 서버에 요청). 멈췄으면 참. */
	bool InterruptPerRoundReload();

	UFUNCTION(Server, Reliable)
	void ServerUseHeldItemOnTeammate(AActor* Teammate);

	/**
	 * 서버가 재장전 요청을 거부했다. 알리지 않으면 소유 클라이언트는 요청을 보낸
	 * 뒤 멈춘 발사가 풀리지 않는다.
	 */
	UFUNCTION(Client, Reliable)
	void ClientRejectReload();

	UFUNCTION()
	void OnRep_HeldItem();

	UFUNCTION()
	void OnRep_HeldItemDraw();

	/**
	 * Holder의 SkeletalMesh 등 손 소켓을 제공하는 컴포넌트다.
	 * 비어 있으면 Owner에서 HandSocketName을 가진 Scene Component를 자동 탐색한다.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "PD|Item|Attachment")
	FComponentReference AttachmentComponent;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "PD|Item|Attachment")
	FName HandSocketName = TEXT("HandItem");

	UPROPERTY(
		EditAnywhere,
		BlueprintReadOnly,
		Category = "PD|Item|Drop",
		meta = (ClampMin = "0.0"))
	float DropForwardDistance = 120.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "PD|Item|Drop")
	float DropHeightOffset = 30.0f;

	UPROPERTY(
		EditAnywhere,
		BlueprintReadOnly,
		Category = "PD|Item|Drop",
		meta = (ClampMin = "0.0"))
	float DropForwardImpulse = 0.0f;

	/** 동료에게 쓸 때 화면 중앙에서 동료를 찾는 Sweep의 굵기다(cm). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "PD|Item|Teammate", meta = (ClampMin = "0.0", Units = "cm"))
	float TeammateAimRadius = 30.0f;

	/** 동료를 찾는 Sweep의 길이다(cm). 카메라가 캐릭터 뒤에 있으므로 사용 거리보다 길다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "PD|Item|Teammate", meta = (ClampMin = "0.0", Units = "cm"))
	float TeammateAimDistance = 1000.0f;

private:
	friend class APDWorldItemActor;

	USceneComponent* ResolveAttachmentComponent(FName SocketName) const;
	bool ClearHeldItemForDestruction(APDWorldItemActor* Item, TFunction<void()> BeforeNotify = {});
	bool ReloadHeldItemAuthority(FGameplayTag AmmoItemId);

	/** 손 아이템의 사용 행동이 이벤트 대상을 받으면 그 Targeting이다. 아니면 null이다. */
	const UPDActionTargeting* ResolveTeammateTargeting() const;

	/** 화면 중앙 에임에 잡힌 동료 중 사용 거리 안에서 가장 가까운 사람이다. */
	AActor* FindAimedTeammate(const UPDActionTargeting& Targeting) const;
	bool UseHeldItemOnTeammateAuthority(AActor* Teammate);
	void BroadcastHeldItemChanged();

	/** 서버에서 방금 손에 든 아이템의 꺼내기 시작·준비 시각을 정한다. */
	void BeginDraw(const APDWorldItemActor& Item);

	/** 이 머신의 꺼내기 몽타주를 지금 손 아이템과 꺼내기 시각에 맞춘다. 같은 꺼내기는 다시 재생하지 않는다. */
	void RefreshDrawPresentation();

	UAnimInstance* ResolveHolderAnimInstance() const;

	/** 꺼내기 시각을 정하고 비교하는 서버 공통 시각이다. */
	float GetServerWorldTime() const;

	UPROPERTY(ReplicatedUsing = OnRep_HeldItem)
	TObjectPtr<APDWorldItemActor> HeldItem;

	UPROPERTY(ReplicatedUsing = OnRep_HeldItemDraw)
	FPDHeldItemDrawStruct HeldItemDraw;

	/** 이 머신이 꺼내기 몽타주를 맞춘 아이템과 시작 시각이다. */
	TWeakObjectPtr<APDWorldItemActor> PresentedDrawItem;
	float PresentedDrawStartServerTime = -1.0f;

	/** 이 머신에서 재생한 꺼내기 몽타주다. 다른 몽타주를 멈추지 않게 이것만 멈춘다. */
	TWeakObjectPtr<UAnimMontage> ActiveDrawMontage;

	UPROPERTY(Transient)
	TObjectPtr<USceneComponent> RuntimeAttachmentComponent;

	/** 자동 발사 무기를 누르고 있는 동안 간격마다 다시 쏜다. */
	void HandleAutomaticFire();
	bool SendShot(APDWorldItemActor* Item);
	void RecordShotSpread(const APDWorldItemActor* Item);

	struct FAccumulatedSpread
	{
		float FractionAfterShot = 0.f;
		double RecoveryStartTime = 0.;
		float GetFractionAt(double WorldTime) const;
	};
	/** 장착 전환으로 무기 액터가 다시 만들어져도 같은 인스턴스의 퍼짐을 이어 간다. */
	TMap<FGuid, FAccumulatedSpread> SpreadByItem;

	/** Press로 활성화된 순간이 곧 한 발인가. Fire Action처럼 발을 따로 세면 아니다. */
	bool DoesPressFireShot(const APDWorldItemActor* Item) const;

	/** 자동이 아니면 0을 돌려준다. */
	float ResolveAutomaticFireInterval(const APDWorldItemActor* Item) const;

	FTimerHandle AutomaticFireTimerHandle;

	/** Press 당시의 아이템이다. Release가 이후에 든 다른 아이템으로 새지 않게 한다. */
	UPROPERTY(Transient)
	TWeakObjectPtr<APDWorldItemActor> InputPressedItem;

	FGameplayAbilitySpecHandle InputPressedAbilityHandle;

	/** 재장전을 요청한 아이템이다. 서버가 거부하면 이 아이템의 요청 상태를 푼다. */
	TWeakObjectPtr<APDWorldItemActor> ReloadRequestedItem;

	/** 막힘 복귀 여유를 적용할 현재 아이템이다. 교체/드롭 시 이전 총의 상태를 넘기지 않는다. */
	TWeakObjectPtr<APDWorldItemActor> ObstructionItem;
	bool bFireObstructed = false;
};
