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
	static constexpr int32 CurrentSaveVersion = 1;

	UPROPERTY()
	int32 SaveVersion = CurrentSaveVersion;

	UPROPERTY()
	FString OwnerId;

	UPROPERTY()
	FPDProfileData Profile;
};
