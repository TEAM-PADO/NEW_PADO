#pragma once

#include "CoreMinimal.h"
#include "PADO/Item/Trait/PDItemTrait.h"
#include "PDItemEquipmentVisualTrait.generated.h"

class USkeletalMesh;
class UStaticMesh;

/**
 * 착용 장비(모자·조끼·배낭)를 입었을 때 몸에 보이는 메시다.
 *
 * Presentation은 바닥과 손에서의 모습이고, 이 Trait은 착용했을 때의 모습이라 따로 둔다.
 * 몸의 Equipment Visual Component가 장착칸에서 이 Trait을 찾아 메시를 붙인다. 무기는 손의
 * 액터로 보이므로 이 Trait을 넣지 않는다.
 *
 * 메시는 착용할 때 비동기로 불러온다. 카탈로그가 아이템 정의를 모두 불러올 때 장비 메시와
 * 텍스처까지 함께 불러오지 않도록 약참조로 둔다.
 */
UCLASS(EditInlineNew, DefaultToInstanced, meta = (DisplayName = "Equipment Visual"))
class PADO_API UPDItemEquipmentVisualTrait : public UPDItemTrait
{
	GENERATED_BODY()

public:
	/** 몸과 같은 스켈레톤의 의상 메시다. StaticMesh와 둘 중 하나만 지정한다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Equipment Visual")
	TSoftObjectPtr<USkeletalMesh> SkeletalMesh;

	/**
	 * 몸 메시별로 따로 맞춘 의상 메시다(키: 캐릭터의 몸 메시, 값: 그 몸에 맞춘 메시).
	 * 체형이 다른 캐릭터는 같은 장비도 맞춘 메시가 다르다. 입은 캐릭터의 몸 메시가 여기 없으면 SkeletalMesh를 쓴다.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Equipment Visual")
	TMap<TSoftObjectPtr<USkeletalMesh>, TSoftObjectPtr<USkeletalMesh>> BodySkeletalMeshes;

	/** 뼈 없이 소켓에 고정하는 메시다. SkeletalMesh와 둘 중 하나만 지정한다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Equipment Visual")
	TSoftObjectPtr<UStaticMesh> StaticMesh;

	/**
	 * 몸의 포즈를 그대로 따른다(Leader Pose). SkeletalMesh에서만 쓸 수 있다.
	 * 켜면 몸 원점에 붙고 아래 소켓·보정은 쓰지 않는다. 의상은 몸과 같은 원점에서 저작되어 있다.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Equipment Visual")
	bool bUseLeaderPose = true;

	/** Leader Pose를 쓰지 않을 때 붙을 몸의 소켓(또는 뼈)이다. 비우면 몸 원점이다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Equipment Visual", meta = (EditCondition = "!bUseLeaderPose"))
	FName AttachSocketName = NAME_None;

	/** Leader Pose를 쓰지 않을 때 소켓 기준 위치·회전·크기 보정이다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Equipment Visual", meta = (EditCondition = "!bUseLeaderPose"))
	FTransform RelativeTransform = FTransform::Identity;

	/**
	 * 입은 동안 가릴 몸의 컴포넌트 이름이다(예: 헬멧은 Hair). 벗으면 되돌린다.
	 * 그 이름의 컴포넌트가 없는 캐릭터는 건너뛴다. 수염이 없는 캐릭터처럼 정상적으로 없을 수 있다.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Equipment Visual")
	TArray<FName> HiddenBodyComponents;

	/** 이 몸 메시를 입은 캐릭터에게 보일 메시의 경로다. 몸별 메시가 없으면 기본 메시, 둘 다 비었으면 빈 경로다. */
	FSoftObjectPath GetMeshPath(const USkeletalMesh* BodyMesh = nullptr) const;

	/** 몸의 포즈를 따라가는가. SkeletalMesh이고 bUseLeaderPose일 때만이다. */
	bool UsesLeaderPose() const { return bUseLeaderPose && !SkeletalMesh.IsNull(); }

	virtual bool Validate(FString& OutError) const override;
};
