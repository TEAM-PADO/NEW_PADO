#pragma once

#include "CoreMinimal.h"
#include "PDItemPresentationStruct.generated.h"

class USkeletalMesh;
class UStaticMesh;

/** 아이템을 들고 있는 동안 AnimBP가 선택할 무기별 자세 키다. */
UENUM(BlueprintType)
enum class EPDHeldPose : uint8
{
	Default = 0,
	Pistol = 1,
	AssaultRifle = 2,
	// Preserve serialized values for legacy non-firearm poses without offering them for new items.
	Heavy = 3 UMETA(Hidden),
	ThrowReady = 4 UMETA(Hidden),
	Shotgun = 5,
	SniperRifle = 6
};

/**
 * 왼손이 총을 잡는 손잡이 모양이다(정조준 §21 B). 플레이어 메타휴먼 후처리 애니가 왼손 손가락에만
 * 이 모양의 자세(/Game/PADO/Player/Anims/Grip/A_PD_LeftGrip_*)를 덮는다. None이면 몸 애니 손 모양 그대로다.
 * 값 순서는 후처리 애니의 'Blend Poses by int' 자식 순서(값 − 1)와 같아야 한다.
 */
UENUM(BlueprintType)
enum class EPDLeftHandGrip : uint8
{
	None = 0,
	Handguard = 1,
	Vertical = 2,
	Angled = 3,
	Pump = 4,
	PistolSupport = 5,
	Forend = 6
};

/** Weapon-specific targets. Disabled items leave the authored animation untouched. */
USTRUCT(BlueprintType)
struct PADO_API FPDWeaponHandIKSettings
{
	GENERATED_BODY()

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hand IK")
	bool bEnabled = false;

	/** Serialized legacy setting. Runtime selection now belongs to UTPSAnimInstance::SelectLeftHandGrip. */
	UPROPERTY(meta = (DeprecatedProperty, DeprecationMessage = "Use named weapon sockets selected by SelectLeftHandGrip."))
	FName LeftHandSocket = NAME_None;

	/** Optional wrist-frame correction in the currently selected grip socket's local space. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hand IK")
	FTransform LeftHandTarget = FTransform::Identity;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hand IK", meta = (ClampMin = "0", ClampMax = "1"))
	float LeftHandWeight = 1.0f;

	/** 왼손 손가락 모양(정조준 §21 B). 왼손 IK가 켜진 만큼만 덮는다(장전·꺼내기처럼 IK가 꺼지면 몸 애니 손 모양). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hand IK")
	EPDLeftHandGrip LeftHandGrip = EPDLeftHandGrip::None;

	/** Additive transform in the animated right hand's local space. The weapon follows it. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hand IK")
	FTransform RightHandOffset = FTransform::Identity;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hand IK", meta = (ClampMin = "0", ClampMax = "1"))
	float RightHandWeight = 0.0f;
};

/** 월드와 손에서 아이템을 표현하는 불변 데이터다. */
USTRUCT(BlueprintType)
struct PADO_API FPDItemPresentationStruct
{
	GENERATED_BODY()

	/** StaticMesh와 SkeletalMesh 중 정확히 하나만 지정한다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Presentation")
	TObjectPtr<UStaticMesh> StaticMesh;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Presentation")
	TObjectPtr<USkeletalMesh> SkeletalMesh;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Presentation")
	FTransform MeshRelativeTransform = FTransform::Identity;

	/** 월드에 놓을 때만 메시 회전에 추가한다. 아이템 액터의 로컬 축 기준이며,
	 * 지면 경사를 적용하기 전에 사용한다. 손에 들 때의 변환과 Grip 정렬에는 영향을 주지 않는다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Presentation|World")
	FRotator WorldRotationOffset = FRotator::ZeroRotator;

	/** 실제 메시 소켓을 Holder 소켓에 일치시킨다. 본 이름은 사용하지 않는다.
	 * 비어 있거나 소켓이 없으면 메시 원점과 MeshRelativeTransform으로 붙인다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Presentation")
	FName GripSocketName = TEXT("Grip");

	/** 비우면 Holder Component의 기본 HandSocketName을 사용한다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Presentation")
	FName HolderSocketNameOverride = NAME_None;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Presentation|Animation")
	EPDHeldPose HeldPose = EPDHeldPose::Default;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Presentation|Animation")
	FPDWeaponHandIKSettings HandIK;

	/** 기존 에셋 호환용이다. 월드 아이템은 상호작용용 Query 충돌만 사용한다. */
	UPROPERTY(
		EditDefaultsOnly,
		BlueprintReadOnly,
		Category = "World",
		meta = (DeprecatedProperty, DeprecationMessage = "World items use query-only interaction collision."))
	FName WorldCollisionProfile = TEXT("OverlapAllDynamic");

	UPROPERTY(
		EditDefaultsOnly,
		BlueprintReadOnly,
		Category = "World",
		meta = (ClampMin = "1.0", Units = "cm"))
	float CollisionRadius = 20.0f;

	/** 기존 에셋 호환용이다. 저장된 값과 관계없이 월드 아이템의 물리는 꺼진다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "World",
		meta = (DeprecatedProperty, DeprecationMessage = "World items are placed on the ground without physics."))
	bool bSimulatePhysicsInWorld = false;

	bool Validate(FString& OutError) const;
};
