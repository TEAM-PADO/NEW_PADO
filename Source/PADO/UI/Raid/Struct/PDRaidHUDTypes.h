#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "PDRaidHUDTypes.generated.h"

class APlayerState;
class UTexture2D;

UENUM(BlueprintType)
enum class EPDRaidHUDMemberStatus : uint8
{
	/** Left: 레이드 도중 스스로 나갔다. Disconnected: 서버 명단에서 사라졌다(연결 끊김). */
	Unknown, Alive, Downed, Dead, Extracted, Disconnected, Extracting, Left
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
	/** 같은 사람 구분값이다. Seamless Travel로 PlayerState가 새로 만들어져도 이어진다. 0이면 PlayerState로 구분한다. */
	UPROPERTY(BlueprintReadOnly) int32 PlayerId = 0;
	UPROPERTY(BlueprintReadOnly) FText Name;
	UPROPERTY(BlueprintReadOnly) float Health = 0.f;
	UPROPERTY(BlueprintReadOnly) float MaxHealth = 0.f;
	UPROPERTY(BlueprintReadOnly) EPDRaidHUDMemberStatus Status = EPDRaidHUDMemberStatus::Unknown;
	/** 기절 중에만 의미가 있다. 남은 기절 체력은 클라이언트에서도 서버 시각으로 계산된다. */
	UPROPERTY(BlueprintReadOnly) float DownedHealth = 0.f;
	UPROPERTY(BlueprintReadOnly) float MaxDownedHealth = 0.f;
	UPROPERTY(BlueprintReadOnly) bool bBeingRevived = false;
	/** 소생받지 못하면 사망까지 남은 초다. 소생 중이거나 알 수 없으면 음수다. */
	UPROPERTY(BlueprintReadOnly) float DownedSeconds = -1.f;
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
