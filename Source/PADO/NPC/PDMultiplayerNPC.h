// Copyright PADO. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "PADO/Interaction/Interface/PDInteractable.h"
#include "PDMultiplayerNPC.generated.h"

class UCapsuleComponent;
class UCommonActivatableWidget;
class UPDNPCPromptComponent;
class USkeletalMeshComponent;

/**
 * 개인 거점에서 멀티플레이로 전환하는 NPC다. 상호작용하면 멀티플레이 창(방 만들기·참가)을 연다.
 * 거점은 혼자 쓰는 공간이라 상호작용한 플레이어가 이 머신의 로컬 플레이어일 때만 창을 연다.
 */
UCLASS(Blueprintable)
class PADO_API APDMultiplayerNPC : public AActor, public IPDInteractable
{
	GENERATED_BODY()

public:
	APDMultiplayerNPC();

	virtual bool CanInteract_Implementation(const FPDInteractionContextStruct& Context) const override;
	virtual bool Interact_Implementation(const FPDInteractionContextStruct& Context) override;

protected:
	/** 상호작용 대상 판정에 쓰는 몸통이다. 상호작용은 Visibility 채널로 대상을 찾는다. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "PADO|NPC")
	TObjectPtr<UCapsuleComponent> Body;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "PADO|NPC")
	TObjectPtr<USkeletalMeshComponent> Mesh;

	/** 다가가면 머리 위 이름표와 "[E] 대화" 안내를 띄운다. 이름은 이 컴포넌트의 Display Name으로 바꾼다. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "PADO|NPC")
	TObjectPtr<UPDNPCPromptComponent> Prompt;

	/** 열 화면이다. 비우면 프로젝트 설정의 멀티플레이 창을 쓴다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "PADO|NPC")
	TSoftClassPtr<UCommonActivatableWidget> ScreenClass;
};
