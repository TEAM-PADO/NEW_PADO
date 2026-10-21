#pragma once

#include "CoreMinimal.h"
#include "Styling/SlateBrush.h"
#include "Core/Station/Enum/PDRegionAccessCode.h"
#include "PDStationSelectionTypes.generated.h"

class APlayerState;

/** UI 표시 자료다. Id는 연결할 코어의 실제 식별자를 사용하며, NAME_None은 미연결 미리보기다. */
USTRUCT(BlueprintType)
struct FPDStationCharacterOption
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FName Id;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FText Name;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FText AbilityName;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FText Description;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FText Usage;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FSlateBrush Portrait;
};

USTRUCT(BlueprintType)
struct FPDStationRegionOption
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FName Id;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FText Name;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FSlateBrush Thumbnail;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bAvailable = false;
	UPROPERTY(BlueprintReadOnly) bool bContentAvailable = false;
	UPROPERTY(BlueprintReadOnly) bool bAllPlayersUnlocked = false;
	UPROPERTY(BlueprintReadOnly) EPDRegionAccessCode AccessCode = EPDRegionAccessCode::InvalidState;
	/** 미해금 참가자와 부족한 조건 등 코어가 알려 준 사유다. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FText UnavailableReason;
};

USTRUCT(BlueprintType)
struct FPDStationMemberSelection
{
	GENERATED_BODY()
	/** 표시 이름/목록 순서로 플레이어를 식별하지 않는다. */
	UPROPERTY(BlueprintReadWrite) TObjectPtr<APlayerState> PlayerState = nullptr;
	UPROPERTY(BlueprintReadWrite) FName CharacterId;
};

/** 서버 확정 결과를 UI에 전달하는 어댑터 입력이다. UI 자체는 선택을 저장하거나 복제하지 않는다. */
USTRUCT(BlueprintType)
struct FPDStationSelectionSnapshot
{
	GENERATED_BODY()
	/** 같은 월드에서 증가하는 코어 상태 개정 번호다. 늦게 온 이전 표시 결과를 거절한다. */
	UPROPERTY(BlueprintReadWrite) int64 Revision = 0;
	UPROPERTY(BlueprintReadWrite) TArray<FPDStationCharacterOption> Characters;
	UPROPERTY(BlueprintReadWrite) TArray<FPDStationMemberSelection> Members;
	UPROPERTY(BlueprintReadWrite) bool bCanSelectCharacter = false;
};

UENUM(BlueprintType)
enum class EPDStationSelectionKind : uint8 { Character, Region };

USTRUCT(BlueprintType)
struct FPDStationSelectionRequest
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly) FGuid RequestId;
	UPROPERTY(BlueprintReadOnly) EPDStationSelectionKind Kind = EPDStationSelectionKind::Character;
	UPROPERTY(BlueprintReadOnly) FName OptionId;
};
