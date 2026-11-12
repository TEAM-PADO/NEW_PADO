#pragma once

#include "CoreMinimal.h"
#include "PADO/Item/Trait/PDItemTrait.h"
#include "PDItemFirstPersonAimTrait.generated.h"

class UAnimSequenceBase;
class USkeletalMesh;
class UStaticMesh;

/** 1인칭 총에 붙여 보일 부품(조준기 등)이다. */
USTRUCT(BlueprintType)
struct PADO_API FPDFirstPersonAimPart
{
	GENERATED_BODY()

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "First Person Aim")
	TSoftObjectPtr<UStaticMesh> Mesh;

	/** 부품을 붙일 1인칭 총의 소켓이다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "First Person Aim")
	FName SocketName = NAME_None;
};

/**
 * 조준(Aiming) 단계를 1인칭으로 보여 주는 총이다. 넣지 않은 무기는 지금처럼 3인칭으로 조준한다.
 *
 * 사수 화면에만 1인칭 총을 보이고, 다른 플레이어에게는 원래 몸과 손의 총이 보인다.
 * 총은 이 아이템의 Presentation 스켈레탈 메시를 그대로 쓴다. 팔은 보이지 않는 리그 메시가
 * 맡는다. 리그가 아래 애니메이션을 재생하고 총이 리그의 소켓을 따라 움직인다.
 * 1인칭 화면과 재생은 플레이어의 First Person Aim Component가 맡는다.
 *
 * 애셋은 조준할 무기를 손에 들 때 비동기로 불러온다. 다 불러오기 전까지는 3인칭으로 조준한다.
 */
UCLASS(EditInlineNew, DefaultToInstanced, meta = (DisplayName = "First Person Aim"))
class PADO_API UPDItemFirstPersonAimTrait : public UPDItemTrait
{
	GENERATED_BODY()

public:
	/** 팔 역할을 하는 리그 메시다. 보이지 않게 두고 아래 애니메이션으로 총을 움직이는 데만 쓴다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Rig")
	TSoftObjectPtr<USkeletalMesh> RigMesh;

	/** 총을 붙일 리그의 소켓(또는 뼈)이다. 총의 원점이 여기에 맞춰진다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Rig")
	FName RigWeaponSocketName = TEXT("weapon_r");

	/** 조준 대기 반복 동작이다. 리그 메시와 같은 스켈레톤이어야 한다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Animation")
	TSoftObjectPtr<UAnimSequenceBase> IdleAnimation;

	/** 조준 이동 반복 동작이다. 이동 속도에 따라 대기와 섞는다. 비우면 이동 중에도 대기 동작이다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Animation")
	TSoftObjectPtr<UAnimSequenceBase> MoveAnimation;

	/** 한 발마다 처음부터 재생하는 리그의 사격 동작이다. 비우면 리그는 사격에 반응하지 않는다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Animation")
	TSoftObjectPtr<UAnimSequenceBase> FireAnimation;

	/** 한 발마다 1인칭 총에 재생하는 부품 동작(노리쇠 등)이다. 총 메시의 스켈레톤용이다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Animation")
	TSoftObjectPtr<UAnimSequenceBase> GunFireAnimation;

	/** 1인칭 총에 붙여 보일 부품이다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Sight")
	TArray<FPDFirstPersonAimPart> Parts;

	/**
	 * 눈이 들여다보는 1인칭 총의 소켓이다. 이 소켓을 화면 중앙의 시선 위에 두고,
	 * 소켓의 X축을 시선 방향에 맞춘다. 탄은 언제나 화면 중앙으로 나가므로 조준기가 그곳을 가리킨다.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Sight")
	FName SightSocketName = NAME_None;

	/** 눈에서 SightSocket까지의 거리다(cm). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Sight", meta = (ClampMin = "0.0", Units = "cm"))
	float SightDistance = 10.0f;

	virtual bool Validate(FString& OutError) const override;

	/** 1인칭 조준에 필요한 애셋 경로다. 비운 선택 항목은 빠진다. */
	void GatherAssetPaths(TArray<FSoftObjectPath>& OutPaths) const;
};
