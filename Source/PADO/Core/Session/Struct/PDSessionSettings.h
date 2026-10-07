#pragma once

#include "CoreMinimal.h"
#include "Core/Session/Enum/PDSessionVisibility.h"
#include "PDSessionSettings.generated.h"

/** 로컬 플레이어가 PADO Listen Server 세션을 생성할 때 사용하는 설정입니다. */
USTRUCT(BlueprintType)
struct FPDSessionSettings
{
	GENERATED_BODY()

	/** Steam App ID 480 사용 중 관련 없는 세션이 표시되지 않게 구분합니다. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Session")
	FString ProductId = TEXT("com.team-pado.pado");

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Session")
	FString RoomName;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Session", meta = (ClampMin = "1", ClampMax = "4"))
	int32 MaxConnections = 4;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Session")
	bool bIsLANMatch = false;

	/** 두 접근 유형 모두 세션 검색 결과에 광고합니다. 비밀번호 데이터는 이 구조체에 저장하지 않습니다. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Session")
	EPDSessionVisibility Visibility = EPDSessionVisibility::Public;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Session")
	bool bAllowJoinInProgress = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Session")
	bool bUseLobbiesIfAvailable = true;
};
