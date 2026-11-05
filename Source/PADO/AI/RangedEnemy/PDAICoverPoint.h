#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "PDAICoverTypes.h"
#include "PDAICoverPoint.generated.h"

class UArrowComponent;

/**
 * 레벨에 수동으로 배치하는 시험용 엄폐 지점이다.
 * 블루프린트에서 두 마커를 옮겨 숨는 위치와 옆 사격 위치를 지정한다.
 */
UCLASS()
class PADO_API APDAICoverPoint : public AActor
{
	GENERATED_BODY()

public:
	APDAICoverPoint();
	FVector GetHideLocation() const;
	FVector GetFireLocation() const;
	EPDAICoverPosture GetHidePosture() const { return HidePosture; }

protected:
	/** Crouching cover fires standing at HidePosition; FirePosition is used by standing cover. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="AI Test|Cover")
	EPDAICoverPosture HidePosture = EPDAICoverPosture::Standing;

	/** 벽 뒤에서 몸을 숨기는 위치다. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="AI Test|Cover")
	TObjectPtr<UArrowComponent> HidePosition;

	/** 벽 옆으로 나와 멈춘 뒤 사격하는 위치다. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="AI Test|Cover")
	TObjectPtr<UArrowComponent> FirePosition;
};
