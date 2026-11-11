// 포함 기능
// - 좀비 애니메이션 연출용 복제 정보: 바라볼 대상(표적 또는 단서 위치), 피격 반응(밀리는 방향·순번)
#pragma once

#include "CoreMinimal.h"
#include "Engine/NetSerialization.h"
#include "PDZombieAnimTypes.generated.h"

/** 서버가 정한 바라볼 대상. 표적이 있으면 표적, 없으면 단서 위치. */
USTRUCT(BlueprintType)
struct FPDZombieLookTarget
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly)
	TObjectPtr<AActor> Actor = nullptr;

	UPROPERTY(BlueprintReadOnly)
	FVector_NetQuantize Location = FVector::ZeroVector;

	UPROPERTY(BlueprintReadOnly)
	bool bActive = false;

	bool operator==(const FPDZombieLookTarget& Other) const
	{
		return bActive == Other.bActive && Actor == Other.Actor && Location.Equals(Other.Location, 1.0f);
	}
};

/** 서버에서 맞을 때마다 순번을 올려 모든 기기가 같은 방향으로 상체를 튕기게 한다. */
USTRUCT(BlueprintType)
struct FPDZombieHitReaction
{
	GENERATED_BODY()

	/** 맞아서 밀리는 수평 방향(공격자에게서 멀어지는 쪽). */
	UPROPERTY(BlueprintReadOnly)
	FVector_NetQuantizeNormal Direction = FVector::ForwardVector;

	/** 맞은 서버 시각. 늦게 받은 오래된 피격은 연출하지 않는다. */
	UPROPERTY(BlueprintReadOnly)
	float ServerTime = -1.0f;

	UPROPERTY(BlueprintReadOnly)
	uint8 Sequence = 0;
};
