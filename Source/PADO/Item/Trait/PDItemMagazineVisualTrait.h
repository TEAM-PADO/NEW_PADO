#pragma once

#include "CoreMinimal.h"
#include "PADO/Item/Trait/PDItemTrait.h"
#include "PDItemMagazineVisualTrait.generated.h"

class UStaticMesh;

/**
 * 재장전 때 탄창을 갈아 끼우는 모습이다. 재장전 몽타주의 Magazine Swap 노티파이 구간 동안
 * 총 메시의 탄창 뼈를 숨기고 캐릭터 손에 탄창 메시를 들게 한다. 화면 표현만 다루며 탄 수와는 상관없다.
 * 넣지 않은 무기는 노티파이가 있어도 아무것도 하지 않는다.
 */
UCLASS(meta = (DisplayName = "Magazine Visual"))
class PADO_API UPDItemMagazineVisualTrait : public UPDItemTrait
{
	GENERATED_BODY()

public:
	/** 손에 들 탄창 메시다(총의 탄창과 같은 모양·크기, 원점은 총에 꽂히는 점). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Magazine")
	TSoftObjectPtr<UStaticMesh> HandMagazineMesh;

	/** 숨길 총 메시의 탄창 뼈다. 탄창 꼭짓점이 이 뼈에만 붙어 있어야 탄창만 사라진다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Magazine")
	FName MagazineBoneName = TEXT("SOCKET_MagMnt");

	/** 탄창을 붙일 캐릭터 메시의 소켓(또는 뼈)이다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Magazine")
	FName HandSocketName = TEXT("hand_l");

	/** 손 소켓 기준 탄창 위치·회전이다. 탄창을 꽂는 순간 총의 탄창 자리와 겹치게 맞춘다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Magazine")
	FTransform HandOffset = FTransform::Identity;

	virtual bool Validate(FString& OutError) const override;
};
