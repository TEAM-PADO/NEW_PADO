// Copyright PADO. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "NPC/PDNPCBase.h"
#include "PADO/Interaction/Interface/PDInteractable.h"
#include "PDMultiplayerNPC.generated.h"

class UCommonActivatableWidget;

/**
 * 개인 거점에서 멀티플레이로 전환하는 NPC다. 상호작용하면 멀티플레이 창(방 만들기·참가)을 연다.
 * 거점은 혼자 쓰는 공간이라 상호작용한 플레이어가 이 머신의 로컬 플레이어일 때만 창을 연다.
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
