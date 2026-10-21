#pragma once

#include "CoreMinimal.h"
#include "Core/Station/Enum/PDRegionAccessCode.h"
#include "PDRegionAccessResult.generated.h"

class APlayerState;

/** 서버가 판정한 지역 접근 결과입니다. 클라이언트가 보내는 해금 값은 사용하지 않습니다. */
USTRUCT(BlueprintType)
struct PADO_API FPDRegionAccessResult
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly)
	FName RegionId;

	UPROPERTY(BlueprintReadOnly)
	EPDRegionAccessCode Code = EPDRegionAccessCode::InvalidState;

	/** 제공 여부와 독립적인 전원 해금 확인입니다. 미제공 지역의 해금됨·추후 제공 표시에 사용합니다. */
	UPROPERTY(BlueprintReadOnly)
	bool bAllPlayersUnlocked = false;

	/** ProfileNotReady 또는 Locked의 원인이 된 현재 파티원입니다. */
	UPROPERTY(BlueprintReadOnly)
	TArray<TObjectPtr<APlayerState>> BlockedPlayers;

	/** 로그와 기본 안내용이며 UI 분기는 Code를 사용합니다. */
	UPROPERTY(BlueprintReadOnly)
	FString Reason;

	bool operator==(const FPDRegionAccessResult& Other) const
	{
		return RegionId == Other.RegionId && Code == Other.Code && bAllPlayersUnlocked == Other.bAllPlayersUnlocked
			&& BlockedPlayers == Other.BlockedPlayers && Reason == Other.Reason;
	}
};
