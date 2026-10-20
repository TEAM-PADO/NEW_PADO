#pragma once

#include "CoreMinimal.h"
#include "GameFramework/SaveGame.h"
#include "Core/Profile/Struct/PDProfileData.h"
#include "PDProfileSaveGame.generated.h"

/** 저장 형식과 소유 계정, 개인 프로필을 담는 로컬 저장 객체입니다. */
UCLASS()
class PADO_API UPDProfileSaveGame : public USaveGame
{
	GENERATED_BODY()

public:
	/** 저장 파일 형식의 버전입니다. 프로필의 변경 순서와 별개입니다. */
	static constexpr int32 CurrentSaveVersion = 3;
	/** 최신 기획에 따라 현재 형식만 읽으며 구버전 파일을 변환하거나 덮어쓰지 않습니다. */
	static constexpr int32 MinimumSupportedSaveVersion = CurrentSaveVersion;

	UPROPERTY()
	int32 SaveVersion = CurrentSaveVersion;

	UPROPERTY()
	FString OwnerId;

	UPROPERTY()
	FPDProfileData Profile;

	/** 성공한 파일의 쓰기 시작 UTC 시각입니다. 실패 시 현재 캐시의 성공 시각을 갱신하지 않습니다. */
	UPROPERTY()
	FDateTime LastSavedAtUtc;
};
