// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"
#include "PDPlayerController.generated.h"

class ATPSCharacterBase;
class UCommonActivatableWidget;
class UInputAction;
class UInputMappingContext;
class UPDInventoryCommandComponent;
class UPDTimedActionProgressWidget;
struct FInputActionValue;

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FPDInputRequestedSignature);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FPDStationRequestResult, FName, Request, bool, bSuccess, const FString&, Reason);

/**
 * 플레이어 입력을 받아 지금 빙의한 ATPSCharacterBase에 의도로 전달한다.
 *
 * 입력 매핑과 바인딩은 컨트롤러가 갖는다. 몸이 바뀌어도(리스폰 등) 입력 설정은
 * 그대로 남는다. 캐릭터는 이동, 시점, 조준, 아이템 사용 같은 동작만 공개한다.
 */
UCLASS(Blueprintable)
class PADO_API APDPlayerController : public APlayerController
{
	GENERATED_BODY()

public:
	explicit APDPlayerController(const FObjectInitializer& ObjectInitializer);

	/** UI와 개발 콘솔이 본인의 준비 또는 준비 취소를 서버에 요청합니다. */
	UFUNCTION(BlueprintCallable, Category = "PADO|Station")
	void RequestSetStationReady(bool bReady);

	/** 방장의 출격 승인을 서버에 요청합니다. */
	UFUNCTION(BlueprintCallable, Category = "PADO|Station")
	void RequestStartStationRaid();

	/** 요청자에게만 승인 또는 거절 사유를 통지합니다. 상태 표시는 GameState를 사용합니다. */
	UPROPERTY(BlueprintAssignable, Category = "PADO|Station")
	FPDStationRequestResult OnStationRequestResult;

	/** Broadcast before forwarding the interaction input to the character. */
	UPROPERTY(BlueprintAssignable, Category = "PADO|Input")
	FPDInputRequestedSignature OnInteractRequested;

	/** Broadcast before forwarding the attack input to the character. */
	UPROPERTY(BlueprintAssignable, Category = "PADO|Input")
	FPDInputRequestedSignature OnAttackRequested;

	/** Broadcast before forwarding the reload input to the character. */
	UPROPERTY(BlueprintAssignable, Category = "PADO|Input")
	FPDInputRequestedSignature OnReloadRequested;

	/** Broadcast before forwarding the drop input to the character. */
	UPROPERTY(BlueprintAssignable, Category = "PADO|Input")
	FPDInputRequestedSignature OnDropRequested;

	UFUNCTION(BlueprintPure, Category = "PADO|Input")
	UInputMappingContext* GetDefaultMappingContext() const { return DefaultMappingContext; }

	/** 지금 빙의한 플레이어 캐릭터다. 다른 Pawn이면 null이다. */
	UFUNCTION(BlueprintPure, Category = "PADO|Input")
	ATPSCharacterBase* GetTPSCharacter() const;

	/** 인벤토리 조작 요청을 서버로 보내는 컴포넌트다. 인벤토리 자체는 PlayerState에 있다. */
	UFUNCTION(BlueprintPure, Category = "PADO|Inventory")
	UPDInventoryCommandComponent* GetInventoryCommandComponent() const { return InventoryCommands; }

    /** 빈사 진입 시 메뉴 입력 모드를 닫아 시점 회전을 되살린다. */
    void CloseInventoryForIncapacitation();

protected:
	virtual void BeginPlay() override;
	virtual void SetupInputComponent() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	/** Priority used when registering the player mapping context with Enhanced Input. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "PADO|Input")
	int32 DefaultMappingPriority = 0;

	/** 게임패드 시점 입력에 곱하는 회전 속도다(초당 각도). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "PADO|Input", meta = (ClampMin = "0"))
	float GamepadLookRate = 120.0f;

	/**
	 * 시간 행동(재장전, 회복품 사용) 진행 막대다. HUD를 이식하기 전까지 쓰는 임시 위젯이며,
	 * 로컬 플레이어 화면에 붙인다. 비우면 띄우지 않는다.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "PADO|UI")
	TSubclassOf<UPDTimedActionProgressWidget> TimedActionProgressClass;

	/** 진행 막대의 화면 순서다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "PADO|UI")
	int32 TimedActionProgressZOrder = 10;

private:
	/** RPC 소유권으로 요청자를 결정하며 외부 플레이어 식별자를 받지 않습니다. */
	UFUNCTION(Server, Reliable)
	void ServerSetStationReady(bool bReady);

	UFUNCTION(Server, Reliable)
	void ServerStartStationRaid();

	UFUNCTION(Client, Reliable)
	void ClientStationRequestResult(FName Request, bool bSuccess, const FString& Reason);

	void AddDefaultMappingContext();
	void RemoveDefaultMappingContext();

	void HandleMove(const FInputActionValue& Value);
	void HandleLook(const FInputActionValue& Value);
	void HandleGamepadLook(const FInputActionValue& Value);
	void HandleJumpStarted();
	void HandleJumpCompleted();
	void HandleSprint(const FInputActionValue& Value);
	void HandleSprintCompleted();
	void HandleWalk(const FInputActionValue& Value);
	void HandleWalkCompleted();
	void HandleCrouch(const FInputActionValue& Value);
	void HandleCrouchCompleted();
	void HandleInteract();
    void HandleInteractReleased();
	void HandleAttackStarted();
	void HandleAttackCompleted();
	void HandleReload();
	void HandleDrop();
	void HandleAimHoldTriggered();
	void HandleAimHoldCompleted();
	void HandleAimToggle();
	void HandleEquipmentSlot1();
	void HandleEquipmentSlot2();
	void HandleInventoryToggle();

	/** 인벤토리 화면을 GameMenu 레이어에 연다. 열 때 진행 중인 시간 행동은 끝난다. */
	void OpenInventoryScreen();

	UFUNCTION()
	void HandleOpenedContainerChanged();
	void HandleQuickslot(int32 Quickslot);
	void HandleTeammateUse();

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "PADO|Input", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UInputMappingContext> DefaultMappingContext;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "PADO|Input", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UInputAction> MoveAction;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "PADO|Input", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UInputAction> LookAction;

	/** 선택 입력이다. 값에 GamepadLookRate와 프레임 시간을 곱해 시점을 돌린다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "PADO|Input", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UInputAction> GamepadLookAction;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "PADO|Input", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UInputAction> JumpAction;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "PADO|Input", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UInputAction> SprintAction;

	/** 선택 입력이다. 누르는 동안 걷기 의도다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "PADO|Input", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UInputAction> WalkAction;

	/** 선택 입력이다. 누르는 동안 앉는다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "PADO|Input", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UInputAction> CrouchAction;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "PADO|Input", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UInputAction> InteractAction;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "PADO|Input", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UInputAction> AttackAction;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "PADO|Input", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UInputAction> ReloadAction;

	/** 선택 입력이다. 비워 두면 드롭 조작을 바인딩하지 않고 나머지 입력은 정상 동작한다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "PADO|Input", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UInputAction> DropAction;

	/** 선택 입력이다. Hold 트리거를 붙여 견착에 사용한다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "PADO|Input", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UInputAction> AimHoldAction;

	/** 선택 입력이다. Tap 트리거를 붙여 조준 토글에 사용한다. Hold와 임계 시간을 맞춘다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "PADO|Input", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UInputAction> AimToggleAction;

	/** 선택 입력이다. 첫 번째 장착칸의 무기를 손에 든다(1번 키). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "PADO|Input", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UInputAction> EquipmentSlot1Action;

	/** 선택 입력이다. 두 번째 장착칸의 무기를 손에 든다(2번 키). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "PADO|Input", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UInputAction> EquipmentSlot2Action;

	/**
	 * 선택 입력이다. 인벤토리 화면을 연다(Tab·I). 화면이 열려 있는 동안은 메뉴 입력 모드라
	 * 이 입력이 오지 않으므로, 닫기는 화면이 같은 키를 직접 받아 처리한다.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "PADO|Input", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UInputAction> InventoryToggleAction;

	/**
	 * 선택 입력이다. 퀵슬롯 3~6번 순서로 넣는다. 누르면(Started) 그 칸의 아이템을 손에 든다.
	 * 인벤토리 화면이 열린 동안은 메뉴 입력 모드라 오지 않고, 화면이 같은 키를 등록으로 받는다.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "PADO|Input", meta = (AllowPrivateAccess = "true"))
	TArray<TObjectPtr<UInputAction>> QuickslotActions;

	/**
	 * 선택 입력이다. 손에 든 아이템을 화면 중앙의 동료에게 쓴다(회복품 우클릭, Started).
	 * 조준과 같은 키다. 퀵슬롯 아이템을 든 동안은 조준하지 않으므로 겹치지 않는다.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "PADO|Input", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UInputAction> TeammateUseAction;

	/** 열어 둔 인벤토리 화면이다. 닫히면 레이어가 놓아 준다. */
	TWeakObjectPtr<UCommonActivatableWidget> InventoryScreen;

	UPROPERTY(Transient)
	TObjectPtr<UPDTimedActionProgressWidget> TimedActionProgress;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "PADO|Inventory", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UPDInventoryCommandComponent> InventoryCommands;

	bool bDefaultMappingContextAdded = false;
};
