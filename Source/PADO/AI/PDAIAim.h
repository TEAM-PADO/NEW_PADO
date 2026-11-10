#pragma once

#include "CoreMinimal.h"

class AActor;

/** AI 공용 조준. 부위는 공격 단위로 고르고, 위치는 현재 포즈에서 읽는다. */
namespace PDAIAim
{
	PADO_API FName SelectBone(const AActor& Observer, const AActor& Target);
	PADO_API FVector GetPoint(const AActor& Target, FName Bone);
	PADO_API bool SelectReachableBone(const AActor& Target, TFunctionRef<bool(const FVector&)> CanReach, FName* OutBone);
}
