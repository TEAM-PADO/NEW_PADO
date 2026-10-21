#pragma once

#include "CoreMinimal.h"
#include "PDFrontEndTypes.generated.h"

UENUM(BlueprintType)
/** StartGame은 방 만들기(세션 생성)다. CreateSlot·LoadSlot은 저장 슬롯을 만들거나 불러온 뒤 방 생성·참가를 선택한다. */
enum class EPDFrontEndOperation : uint8 { QuerySlots, QuerySessions, StartGame, DeleteSlot, JoinSession, JoinAddress, CreateSlot, LoadSlot };

USTRUCT(BlueprintType)
struct FPDFrontEndSlot
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 SlotIndex = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bOccupied = false;
	/** 점유된 슬롯을 읽을 수 있다. 손상·다른 버전·다른 계정 파일은 시작하지 못하고 삭제만 할 수 있다. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bReadable = true;
	/** 끝나지 않은 출격 기록이 있다. 불러오면 그때 가지고 나간 휴대품을 잃는다. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bHasUnfinishedRaid = false;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FText DisplayName;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FText Description;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FDateTime LastSavedAtUtc;
};

USTRUCT(BlueprintType)
struct FPDFrontEndSession
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString SessionId;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FText DisplayName;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 Players = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 Capacity = 4;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bCanJoin = true;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bRequiresPassword = false;
};

/** UI forwards a request; save/session owners determine results and travel. Never log Password. */
USTRUCT(BlueprintType)
struct FPDFrontEndRequest
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly) FGuid RequestId;
	UPROPERTY(BlueprintReadWrite) EPDFrontEndOperation Operation = EPDFrontEndOperation::QuerySlots;
	UPROPERTY(BlueprintReadWrite) int32 SlotIndex = INDEX_NONE;
	UPROPERTY(BlueprintReadWrite) FString RoomName;
	UPROPERTY(BlueprintReadWrite) bool bFriendsOnly = false;
	UPROPERTY(BlueprintReadWrite) FString Password;
	UPROPERTY(BlueprintReadWrite) FString Destination;
};
