#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "PDRaidHUDTypes.generated.h"

class APlayerState;
class UTexture2D;

UENUM(BlueprintType)
enum class EPDRaidHUDMemberStatus : uint8
{
	Unknown, Alive, Downed, Dead, Extracted, Disconnected
};

/** UI용 자료다. 위치와 이용 가능 여부는 탈출 기능 담당이 제공한다. */
USTRUCT(BlueprintType)
struct FPDRaidHUDExtraction
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FName Id;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FText Name;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FVector Location = FVector::ZeroVector;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bAvailable = true;
};

USTRUCT(BlueprintType)
struct FPDRaidHUDMember
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly) TObjectPtr<APlayerState> PlayerState;
	UPROPERTY(BlueprintReadOnly) FText Name;
	UPROPERTY(BlueprintReadOnly) float Health = 0.f;
	UPROPERTY(BlueprintReadOnly) float MaxHealth = 0.f;
	UPROPERTY(BlueprintReadOnly) EPDRaidHUDMemberStatus Status = EPDRaidHUDMemberStatus::Unknown;
	/** 기절 중에만 의미가 있다. 남은 기절 체력은 클라이언트에서도 서버 시각으로 계산된다. */
	UPROPERTY(BlueprintReadOnly) float DownedHealth = 0.f;
	UPROPERTY(BlueprintReadOnly) float MaxDownedHealth = 0.f;
	UPROPERTY(BlueprintReadOnly) bool bBeingRevived = false;
};

USTRUCT(BlueprintType)
struct FPDRaidHUDItem
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly) FGameplayTag ItemId;
	UPROPERTY(BlueprintReadOnly) FText Name;
	UPROPERTY(BlueprintReadOnly) TObjectPtr<UTexture2D> Icon;
	UPROPERTY(BlueprintReadOnly) int32 Count = 0;
};
