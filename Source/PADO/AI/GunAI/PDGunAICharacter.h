// 포함 기능
// - 총을 쏘는 AI 몸 공용(드론·센트리). AI 공용 몸(ASC·체력·전투 Attribute·인벤토리)에 장비 프리셋, 무기 조작, 사격 능력을 붙인다
// - 시야 위치는 지정한 메시 소켓(카메라·레이저 등), 시야 방향은 자식이 정하는 바라보는 방향(GetLookRotation)이다
// - 교전 중 무기 전개 상태를 복제한다(ABP 전개 모션·총 조준이 모든 머신에서 읽는다)
// - 최대 체력은 서버가 처음 한 번 넣는다. 사망은 공용 체력 경로(래그돌·시체 소지품)를 따르고,
//   파괴음·파괴 이펙트와 BP 이벤트는 모든 머신에서 한 번 낸다
// - 탐조등(공용 탐조등 컴포넌트)과 빛줄기 메시. 시야 소켓에서 바라보는 방향을 비추고, 경계 중이면 경계 색이다
// - 보조 히트박스: 얇은 몸을 보강하는 구체 콜리전. 총알(Weapon 채널)만 막고 명중으로 처리된다. 죽으면 끈다
#pragma once

#include "CoreMinimal.h"
#include "PADO/AI/PDAICharacterBase.h"
#include "PADO/Character/Enum/PDLifeState.h"
#include "PDGunAICharacter.generated.h"

class UGameplayAbility;
class UNiagaraSystem;
class USoundAttenuation;
class USoundBase;
class USphereComponent;
class UStaticMeshComponent;
class UPDAIEquipmentComponent;
class UPDAIWeaponControlComponent;
class UPDSearchLightComponent;

UCLASS(Abstract)
class PADO_API APDGunAICharacter : public APDAICharacterBase
{
	GENERATED_BODY()

public:
	explicit APDGunAICharacter(const FObjectInitializer& ObjectInitializer);

	virtual void GetActorEyesViewPoint(FVector& OutLocation, FRotator& OutRotation) const override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	UFUNCTION(BlueprintPure, Category="PADO|AI|Gun")
	UPDAIEquipmentComponent* GetAIEquipmentComponent() const { return AIEquipment; }
	UPDAIWeaponControlComponent* GetWeaponControlComponent() const { return WeaponControl; }
	TSubclassOf<UGameplayAbility> GetAttackAbilityClass() const { return AttackAbilityClass; }

	/** 서버만 바꾼다. */
	void SetWeaponDeployed(bool bDeployed);
	UFUNCTION(BlueprintPure, Category="PADO|AI|Gun")
	bool IsWeaponDeployed() const { return bWeaponDeployed; }

	/**
	 * 바라보는 방향(월드). 시야 방향·탐조등·ABP 총 조준이 함께 쓴다. 기본은 서버의 컨트롤러 회전, 클라이언트의 몸 방향과 복제된 조준 높이다.
	 * 사격 판정 시점(컨트롤러 GetPlayerViewPoint)은 발마다 퍼짐이 섞이므로 이 값과 다를 수 있다.
	 */
	virtual FRotator GetLookRotation() const;
	/** 탐조등을 경계 색으로 켠다. 기본은 무기를 펼친 동안이다. */
	virtual bool IsSearchLightAlert() const { return bWeaponDeployed; }
	/** ABP가 총 조준 각도를 재는 기준 회전. 기본은 몸 회전이다. */
	virtual FRotator GetAimReferenceRotation() const { return GetActorRotation(); }
	/** ABP 호버 흔들림을 쓴다. 날아다니는 몸만 쓴다. */
	virtual bool UsesHoverAnimation() const { return false; }

	UPDSearchLightComponent* GetSearchLight() const { return SearchLight; }
	UStaticMeshComponent* GetSearchBeam() const { return SearchBeam; }
	USphereComponent* GetHitAssist() const { return HitAssist; }

protected:
	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void PostInitializeComponents() override;
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void PossessedBy(AController* NewController) override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	/** 사망 순간 모든 머신에서 한 번. 공용 파괴 연출 앞에 자식 연출(엔진음 멈춤 등)을 둔다. */
	virtual void OnDeathPresented() {}
	/** 사망 순간 모든 머신에서 한 번 부른다. 공용 파괴 연출 뒤에 추가 연출을 둔다(래그돌은 공용 체력 경로가 한다). */
	UFUNCTION(BlueprintImplementableEvent, Category="PADO|AI|Gun", meta=(DisplayName="On Died"))
	void BP_OnDied();
	/** 탐조등의 켜짐·방향·색을 한 프레임 갱신한다. */
	void UpdateSearchLight(float DeltaSeconds);

	/** 사망 위치에서 한 번 재생한다. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|AI|Gun|Presentation")
	TObjectPtr<USoundBase> DeathSound;
	UPROPERTY(EditDefaultsOnly, Category="PADO|AI|Gun|Presentation")
	TObjectPtr<USoundAttenuation> DeathSoundAttenuation;
	UPROPERTY(EditDefaultsOnly, Category="PADO|AI|Gun|Presentation")
	TObjectPtr<UNiagaraSystem> DeathEffect;

	/**
	 * 탐조등. 시야 소켓(EyeSocketName)에서 나온다. 색·움직임·빛줄기 값은 이 컴포넌트의 PADO|SearchLight에서,
	 * 밝기·원뿔 각도·거리·그림자는 같은 컴포넌트의 조명 설정에서 바꾼다.
	 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="PADO|AI|Gun|SearchLight")
	TObjectPtr<UPDSearchLightComponent> SearchLight;
	/** 빛줄기 메시. 탐조등 아래 붙어 함께 돈다. 메시·머티리얼은 BP에서 정한다(엔진 원뿔 + M_DroneSearchBeam 계열). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="PADO|AI|Gun|SearchLight")
	TObjectPtr<UStaticMeshComponent> SearchBeam;

	/**
	 * 보조 히트박스. 메시가 얇아 맞히기 어려운 몸을 보강한다. 반지름(Sphere Radius)·위치는 BP에서 조절한다.
	 * 오브젝트 유형이 Pawn이어야 총기 판정이 명중으로 본다(다른 유형이면 벽처럼 탄만 막는다). Weapon 채널만 막아
	 * 플레이어 이동·시야·카메라에는 영향이 없다. 맞은 탄은 본 이름이 없어 머리가 아닌 몸 명중으로 처리된다.
	 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="PADO|AI|Gun")
	TObjectPtr<USphereComponent> HitAssist;

	/** 최대 체력. 서버가 처음 한 번 넣고 체력을 가득 채운다. 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|AI|Gun", meta=(ClampMin="1.0"))
	float MaxHealth = 100.0f;
	/**
	 * 한 발 피해에 더하는 공격력(AttackPower)이다. 무기 DA를 레이드와 함께 쓰면서 이 적만 더 아프게 쏘게 할 때 쓴다.
	 * 한 발 피해 = (무기 피해 + 이 값) × 탄약 배율. 기본 0이라 다른 적은 그대로다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="PADO|AI|Gun", meta=(ClampMin="0.0"))
	float AttackPowerBonus = 0.0f;
	/** 시야(감지 시작점·사격 판정 시작점·탐조등) 소켓. 비우거나 메시에 없으면 캡슐 중심을 쓴다. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|AI|Gun")
	FName EyeSocketName = NAME_None;
	/** 교전 중 실행하는 사격 능력. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|AI|Gun")
	TSubclassOf<UGameplayAbility> AttackAbilityClass;

	/** 공용 인벤토리에 무기·시작 탄약 프리셋을 적용한다. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="PADO|AI|Gun")
	TObjectPtr<UPDAIEquipmentComponent> AIEquipment;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="PADO|AI|Gun")
	TObjectPtr<UPDAIWeaponControlComponent> WeaponControl;

private:
	UFUNCTION()
	void HandleLifeStateChanged(EPDLifeState PreviousState, EPDLifeState NewState);
	/** 서버에서 ASC가 준비된 첫 시점에 한 번 MaxHealth를 넣는다. */
	void ApplyMaxHealth();

	UPROPERTY(Replicated)
	bool bWeaponDeployed = false;
	bool bDiedPresented = false;
	bool bHealthApplied = false;
};
