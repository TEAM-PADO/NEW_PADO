#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Interaction/Interface/PDInteractable.h"
#include "PDStationPreparationDoor.generated.h"

/** 캠프 준비 화면의 월드 진입점. 문 자체는 선택/준비/출격을 실행하지 않는다. */
UCLASS(Blueprintable)
class PADO_API APDStationPreparationDoor : public AActor, public IPDInteractable
{
	GENERATED_BODY()
public:
	APDStationPreparationDoor();
	virtual bool CanInteract_Implementation(const FPDInteractionContextStruct& Context) const override;
	virtual bool Interact_Implementation(const FPDInteractionContextStruct& Context) override;
	/** 기존 문 외형으로 교체하거나 문 BP에 이 클래스를 부모로 지정할 수 있다. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly) TObjectPtr<class UStaticMeshComponent> DoorMesh;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly) TObjectPtr<class UPDNPCPromptComponent> Prompt;
};
