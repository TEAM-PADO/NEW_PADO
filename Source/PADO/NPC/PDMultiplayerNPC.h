// Copyright PADO. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "NPC/PDNPCBase.h"
#include "PADO/Interaction/Interface/PDInteractable.h"
#include "PDMultiplayerNPC.generated.h"

class UCommonActivatableWidget;

/**
 * 개인 거점 폐지 전 에셋 참조를 읽기 위한 이행용 클래스다. 상호작용은 항상 거절한다.
 * 방 생성·참가는 메인 메뉴에서 데이터 선택 후에만 제공한다.
 */
UCLASS(Blueprintable)
class PADO_API APDMultiplayerNPC : public APDNPCBase, public IPDInteractable
{
	GENERATED_BODY()

public:
	APDMultiplayerNPC();

	virtual bool CanInteract_Implementation(const FPDInteractionContextStruct& Context) const override;
	virtual bool Interact_Implementation(const FPDInteractionContextStruct& Context) override;

protected:
	/** 열 화면이다. 비우면 프로젝트 설정의 멀티플레이 창을 쓴다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "PADO|NPC")
	TSoftClassPtr<UCommonActivatableWidget> ScreenClass;
};
