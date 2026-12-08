// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "AbilitySystemInterface.h"
#include "GameFramework/Character.h"
#include "PDCharacterBase.generated.h"

class UAbilitySystemComponent;
class UPDAbilitySystemComponent;
class UPDCorpseLootComponent;
class UPDEquipmentVisualComponent;
class UPDHealthComponent;
class UPDHeldItemComponent;
class UPDInteractionComponent;
class UPDKnockbackComponent;
class UPhysicalMaterial;
struct FOnAttributeChangeData;

/**
 * PADO 캐릭터가 공유하는 몸이다.
 *
 * 플레이어와 유사한 캐릭터가 똑같이 반응해야 하는 것(Ability System 연결,
 * 이동 속도 Attribute, 넉백, 아이템 보유, 착용 장비 외형, 시체)을 여기에 둔다. 카메라·조준·입력처럼
 * 조종하는 사람에게만 의미가 있는 것은 파생 클래스가 가진다.
 *
 * ASC가 어디 있는지는 가정하지 않는다. 플레이어는 PlayerState가 소유하고,
 * 플레이어가 아닌 캐릭터는 자기 자신이 소유한다. 파생 클래스가 자기 초기화
 * 경계에서 InitializeAbilitySystem으로 이 몸을 아바타로 연결한다.
 */
UCLASS(Abstract)
class PADO_API APDCharacterBase
	: public ACharacter
	, public IAbilitySystemInterface
{
	GENERATED_BODY()

public:
	explicit APDCharacterBase(const FObjectInitializer& ObjectInitializer);

	virtual UAbilitySystemComponent* GetAbilitySystemComponent() const override;
	/** 공용 이동 스탯의 배율이다. AI의 일시적인 달리기 속도도 이 값을 곱한다. */
	float GetMoveSpeedScale() const { return AppliedMoveSpeedScale; }
	virtual void Landed(const FHitResult& Hit) override;

	/**
	 * 이 몸을 아바타로 ASC에 연결한다.
	 *
	 * 초기화 경계마다 여러 번 불려도 안전하다. 다른 ASC로 바뀌면 이전 연결을
	 * 먼저 풀고, 같은 ASC를 다른 몸이 아직 아바타로 쥐고 있으면 그 몸을 내보낸다.
	 */
	void InitializeAbilitySystem(
		UPDAbilitySystemComponent* InAbilitySystem,
		AActor* InOwnerActor);

	UFUNCTION(BlueprintPure, Category = "PADO|Ability")
	UPDAbilitySystemComponent* GetPDAbilitySystemComponent() const;

	UFUNCTION(BlueprintPure, Category = "PADO|Item")
	UPDHeldItemComponent* GetHeldItemComponent() const
	{
		return HeldItemComponent;
	}

	UFUNCTION(BlueprintPure, Category = "PADO|Interaction")
	UPDInteractionComponent* GetInteractionComponent() const
	{
		return InteractionComponent;
	}

	UFUNCTION(BlueprintPure, Category = "PADO|Health")
	UPDHealthComponent* GetHealthComponent() const
	{
		return HealthComponent;
	}

	UFUNCTION(BlueprintPure, Category = "PADO|Loot")
	UPDCorpseLootComponent* GetCorpseLootComponent() const
	{
		return CorpseLootComponent;
	}

	UFUNCTION(BlueprintPure, Category = "PADO|Item")
	UPDEquipmentVisualComponent* GetEquipmentVisualComponent() const
	{
		return EquipmentVisualComponent;
	}

	/** 살아 있는가. 빈사나 사망이면 false다. */
	UFUNCTION(BlueprintPure, Category = "PADO|Health")
	bool IsAlive() const;

	UFUNCTION(BlueprintPure, Category = "PADO|Health")
	bool IsDead() const;

	/**
	 * 공용 머리 판정이다. Target이 PADO 캐릭터이고 맞은 뼈가 그 캐릭터의 HeadHitBones에 있으면 true다.
	 * 무기의 머리 배율과 헬멧 등급이 이 판정을 함께 쓴다. 골격마다 머리 뼈 이름이 달라서 맞은 쪽이 정한다.
	 */
	static bool IsHeadHit(const AActor* Target, const FHitResult& Hit);

	/**
	 * 손으로 하던 행동을 끊는다. 진행 중인 Action은 실행하지 않고 취소하고,
	 * 누르고 있던 방아쇠를 놓고, 서버에서는 재장전을 취소한다. 서버와 이 몸을
	 * 조종하는 머신에서 부른다.
	 *
	 * 무기를 든 동안 활성인 Fire Action은 취소되지 않고 방아쇠만 놓인다.
	 */
	void InterruptHandActions();

	/**
	 * 서버에서 진행 중인 시간 행동(재장전, 회복품 사용 등)을 결과 없이 끝낸다. 인벤토리를
	 * 열거나 바닥 물품을 주울 때 부른다. 끝낸 것이 있었으면 true다.
	 */
	bool CancelTimedActions();

	/**
	 * 서버에서, 진행 중인 시간 행동 Ability(소생, 회복품 사용)만 결과 없이 끝낸다. 재장전은 두다.
	 * 조준을 올리거나 쏘거나 다른 행동을 시작할 때 부른다(2026-12-07). 끝낸 것이 있었으면 true다.
	 */
	bool CancelTimedActionAbilities();

	/**
	 * 서버에서, 죽은 몸의 소지품을 정리한다. 사망 처리가 부른다. 몸은 시체가 되고, 조종하던 플레이어의
	 * 인벤토리와 장착칸은 손의 무기까지 시체로 옮긴다. 그 밖에 손에 든 물건은 손 자리에서 떨어뜨린다.
	 */
	void ReleaseBelongingsOnDeath();

	/**
	 * 사망 연출(사망 모션·래그돌)을 건너뛰고 그 자리에서 멈출지. 서버와 각 클라이언트에서 따로 묻는다.
	 * 최종 보스 처치가 엔딩 컷신으로 바로 이어질 때처럼 다른 연출이 사망을 대신하는 경우에 켠다.
	 */
	virtual bool ShouldSkipDeathPresentation() const { return false; }

	/** 명중 연출이 맞은 바디의 물리 재질 대신 쓸 재질입니다. 비어 있으면 맞은 바디의 재질을 씁니다. */
	UPhysicalMaterial* GetImpactPhysicalMaterial() const { return ImpactPhysicalMaterial; }

protected:
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "PADO|Health|Fall Damage")
	bool bEnableFallDamage = true;

	/** 이 속도 이하의 착지는 안전하다. 중력 방향 속도만 사용한다(cm/s). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "PADO|Health|Fall Damage",
		meta = (ClampMin = "0.0", Units = "cm/s", EditCondition = "bEnableFallDamage"))
	float SafeLandingSpeed = 900.0f;

	/** 이 속도 이상이면 최대 체력만큼 피해를 준다. 사이 구간은 선형으로 증가한다(cm/s). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "PADO|Health|Fall Damage",
		meta = (ClampMin = "0.0", Units = "cm/s", EditCondition = "bEnableFallDamage"))
	float MaxDamageLandingSpeed = 1600.0f;

	/**
	 * 머리·얼굴로 판정할 뼈다. 총알이 맞는 몸의 물리 에셋 바디 이름과 정확히 같아야 한다.
	 * 보이는 몸이 따로 있으면(Health의 RagdollMeshComponent) 그 몸의 물리 에셋을 기준으로 한다.
	 * 비우거나 물리 에셋에 없는 이름만 있으면 머리 판정이 없다. 머리 배율이 없는 보스는 BP에서 비운다.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "PADO|Combat")
	TArray<FName> HeadHitBones = { FName(TEXT("head")) };

	/**
	 * 명중 연출(GameplayCue)의 표면 판정에 쓸 물리 재질입니다. 드론·센트리처럼 몸 전체가 같은 재질인 대상에서
	 * 바디마다 재질을 넣지 않고 한 번에 정합니다. Cue Notify의 표면 조건(예: Metal이면 피 대신 불꽃)이 이 값을 봅니다.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "PADO|Combat")
	TObjectPtr<UPhysicalMaterial> ImpactPhysicalMaterial;

private:
	void ApplyFallDamage(float LandingSpeed);

	/**
	 * 이 몸과 ASC의 연결을 푼다. 아직 이 몸이 아바타면 활성 실행을 끝내고
	 * 아바타를 비운다. 다른 몸이 이미 넘겨받았다면 그쪽 연결은 건드리지 않는다.
	 */
	void UninitializeAbilitySystem();

	void PushMoveSpeedToMovement();
	void HandleMoveSpeedChanged(const FOnAttributeChangeData& ChangeData);

	/** MoveSpeed Attribute를 기본값에 대한 비율로 바꿔 무브먼트에 전달한다. */
	void ApplyMoveSpeedToMovement(float MoveSpeed);

	void HandleUnaimedSpeedScaleChanged(const FOnAttributeChangeData& ChangeData);

	/** 조준하지 않을 때만 곱하는 배율을 무브먼트에 전달한다. */
	void ApplyUnaimedSpeedScaleToMovement(float Scale);

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "PADO|Item", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UPDHeldItemComponent> HeldItemComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "PADO|Ability", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UPDKnockbackComponent> KnockbackComponent;

	/** 상호작용 대상을 고르고 서버에 요청한다. 손 닿는 거리를 가진다. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "PADO|Interaction", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UPDInteractionComponent> InteractionComponent;

	/** 생명 상태다. 연결된 ASC의 체력을 보고 빈사·사망을 정한다. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "PADO|Health", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UPDHealthComponent> HealthComponent;

	/** 죽으면 소지품이 남는 시체 보관함이다. 살아 있는 동안에는 상호작용 대상이 아니다. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "PADO|Loot", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UPDCorpseLootComponent> CorpseLootComponent;

	/** 입은 모자·조끼·배낭을 모두에게 보인다. 시체가 되면 시체에 남은 장비만 보인다. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "PADO|Item", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UPDEquipmentVisualComponent> EquipmentVisualComponent;

	/** 연결된 ASC다. 이 몸이 소유하지 않을 수 있으므로 약참조로 둔다. */
	TWeakObjectPtr<UPDAbilitySystemComponent> AbilitySystem;

	FDelegateHandle MoveSpeedChangedHandle;
	float AppliedMoveSpeedScale = 1.0f;
	FDelegateHandle UnaimedSpeedScaleChangedHandle;
};
