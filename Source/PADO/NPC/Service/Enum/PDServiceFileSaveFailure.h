// Copyright PADO. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "PDServiceFileSaveFailure.generated.h"

/** 파일 저장 실패 분류입니다. 코어의 원래 실패 코드를 이 분류로 바꿔 보내고, 자세한 내용은 진단 문구로 둡니다. */
UENUM(BlueprintType)
enum class EPDServiceFileSaveFailure : uint8
{
	None,
	/** 저장소를 쓸 수 없습니다(계정·경로 등). */
	StorageUnavailable,
	/** 쓰기에 실패했습니다. */
	WriteFailed,
	/** 저장할 값이 잘못됐습니다. */
	InvalidData,
	Other
};
