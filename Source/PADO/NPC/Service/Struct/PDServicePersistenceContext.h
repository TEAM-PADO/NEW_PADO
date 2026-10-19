// Copyright PADO. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "PDServicePersistenceContext.generated.h"

/**
 * NPC 진행을 어느 세션·프로필·복원 세대에 묶을지 정하는 문맥입니다. 서버가 소유자 플레이어에게 묶은 값만 받고,
 * 클라이언트가 고른 값을 받는 RPC는 만들지 않습니다. ID끼리는 같은지만 보고 크기를 비교하지 않습니다.
 */
USTRUCT(BlueprintType)
struct PADO_API FPDServicePersistenceContext
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly)
	FGuid SessionId;

	UPROPERTY(BlueprintReadOnly)
	FGuid ProfileId;

	/** 복원 시작마다 코어가 만듭니다. 지난 세대의 복원·알림을 막는 데 씁니다. */
	UPROPERTY(BlueprintReadOnly)
	FGuid RestoreGenerationId;

	/**
	 * NPC 요청 번호가 이어지는 한 구간입니다. NPC가 Begin에서 만들거나 유지해 결과로 돌려주고, 코어는 세션·프로필에
	 * 연결해 추적합니다. 세션·프로필이 바뀔 때만 새로 만들며 맵 복원만으로는 바꾸지 않습니다. Begin 입력에서는 무시합니다.
	 */
	UPROPERTY(BlueprintReadOnly)
	FGuid RequestContextId;

	bool operator==(const FPDServicePersistenceContext& Other) const
	{
		return SessionId == Other.SessionId && ProfileId == Other.ProfileId
			&& RestoreGenerationId == Other.RestoreGenerationId && RequestContextId == Other.RequestContextId;
	}
	bool operator!=(const FPDServicePersistenceContext& Other) const { return !(*this == Other); }
};
