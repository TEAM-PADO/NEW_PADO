// 포함 기능
// - 맵에 배치해 크기와 방향을 조절하는 보스 활동 구역
// - Box의 가로·세로 범위로 플레이어와 공격 목표 위치 판정
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "PDBossArena.generated.h"

class UBoxComponent;

UCLASS(Blueprintable)
class PADO_API APDBossArena : public AActor
{
	GENERATED_BODY()

public:
	APDBossArena();

	UFUNCTION(BlueprintPure, Category="PADO|Boss|Arena")
	bool ContainsLocation2D(const FVector& Location) const;

protected:
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="PADO|Boss|Arena")
	TObjectPtr<UBoxComponent> ArenaBox;
};
