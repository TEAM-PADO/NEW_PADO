#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "PADO/Item/Struct/PDItemInstance.h"
#include "PDRaidResultPresentation.generated.h"

/** 결과 화면에 표시할 서버 확정 레이드 종료 사유입니다. Unknown은 결과 생성 전의 안전한 기본값입니다. */
UENUM(BlueprintType)
enum class EPDRaidResultEndReason : uint8
{
	Unknown UMETA(DisplayName = "Unknown"),
	SafeExtraction UMETA(DisplayName = "Safe Extraction"),
	Death UMETA(DisplayName = "Death"),
	ConnectionClosed UMETA(DisplayName = "Connection Closed")
};

/** 서버·클라이언트 진단 로그가 같은 사유 문자열을 사용하게 합니다. */
namespace PDRaidResultPresentation
{
	inline const TCHAR* ToLogString(const EPDRaidResultEndReason EndReason)
	{
		switch (EndReason)
		{
		case EPDRaidResultEndReason::SafeExtraction: return TEXT("SafeExtraction");
		case EPDRaidResultEndReason::Death: return TEXT("Death");
		case EPDRaidResultEndReason::ConnectionClosed: return TEXT("ConnectionClosed");
		default: return TEXT("Unknown");
		}
	}
}

/** 결과 화면의 목록 한 칸입니다. 실제 인벤토리 슬롯을 조작하는 자료가 아닙니다. */
USTRUCT(BlueprintType)
struct PADO_API FPDRaidResultItem
{
	GENERATED_BODY()

	/** 원본 스택의 영속 ID입니다. 종류별로 합친 차이 항목에서는 비어 있을 수 있습니다. */
	UPROPERTY(BlueprintReadOnly, Category = "PADO|Raid|Result")
	FGuid InstanceId;

	UPROPERTY(BlueprintReadOnly, Category = "PADO|Raid|Result")
	FGameplayTag ItemId;

	UPROPERTY(BlueprintReadOnly, Category = "PADO|Raid|Result")
	int32 Quantity = 0;

	/** 무기 등 개체에 기록된 현재 장전 탄 수입니다. */
	UPROPERTY(BlueprintReadOnly, Category = "PADO|Raid|Result")
	int32 LoadedAmmo = 0;

	UPROPERTY(BlueprintReadOnly, Category = "PADO|Raid|Result")
	FGameplayTag LoadedAmmoItemId;
};

/**
 * 서버가 확정한 개인 레이드 결과의 표시 전용 사본입니다.
 *
 * 저장 체크포인트와 달리 이 값은 저장·지급·손실을 다시 실행하지 않습니다. 소유 클라이언트의
 * GameInstance에만 보관하여 관전, Seamless Travel, 정거장 결과 화면이 같은 결과를 읽습니다.
 */
USTRUCT(BlueprintType)
struct PADO_API FPDRaidResultPresentation
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "PADO|Raid|Result")
	FGuid RaidId;

	UPROPERTY(BlueprintReadOnly, Category = "PADO|Raid|Result")
	FName RegionId;

	UPROPERTY(BlueprintReadOnly, Category = "PADO|Raid|Result")
	bool bExtracted = false;

	/** bExtracted보다 구체적인 표시용 종료 사유입니다. 결과 확정과 저장 정책을 다시 실행하지 않습니다. */
	UPROPERTY(BlueprintReadOnly, Category = "PADO|Raid|Result")
	EPDRaidResultEndReason EndReason = EPDRaidResultEndReason::Unknown;

	UPROPERTY(BlueprintReadOnly, Category = "PADO|Raid|Result")
	bool bPartyResolved = false;

	/** 실제 레이드 시작부터 이 개인 결과가 서버에서 확정될 때까지의 시간입니다. */
	UPROPERTY(BlueprintReadOnly, Category = "PADO|Raid|Result")
	float SurvivalSeconds = 0.0f;

	/** 서버에서 AI 처치 수를 확정한 경우 true입니다. true일 때 0은 실제 0킬입니다. */
	UPROPERTY(BlueprintReadOnly, Category = "PADO|Raid|Result")
	bool bHasKillCount = false;

	UPROPERTY(BlueprintReadOnly, Category = "PADO|Raid|Result")
	int32 KillCount = 0;

	/** 결과 확정 뒤 실제로 보존되는 전체 개인 물품입니다. */
	UPROPERTY(BlueprintReadOnly, Category = "PADO|Raid|Result")
	TArray<FPDRaidResultItem> FinalItems;

	/** 결과 확정 시 휴대품. 인벤토리·장비·안전주머니를 포함하며 정거장 창고는 제외합니다. */
	UPROPERTY(BlueprintReadOnly, Category = "PADO|Raid|Result")
	TArray<FPDRaidResultItem> ReturnedItems;

	UPROPERTY(BlueprintReadOnly, Category = "PADO|Raid|Result")
	int32 ReturnedItemCount = 0;

	/** 시작 후 늘어난 물품입니다. 실패한 레이드에서는 잃기 전의 서버 스냅샷과 비교합니다. */
	UPROPERTY(BlueprintReadOnly, Category = "PADO|Raid|Result")
	TArray<FPDRaidResultItem> AcquiredItems;

	/** 레이드 종료에서 실제로 사라진 물품입니다. 안전주머니·창고 보존분은 포함하지 않습니다. */
	UPROPERTY(BlueprintReadOnly, Category = "PADO|Raid|Result")
	TArray<FPDRaidResultItem> LostItems;

	UPROPERTY(BlueprintReadOnly, Category = "PADO|Raid|Result")
	int32 FinalItemCount = 0;

	UPROPERTY(BlueprintReadOnly, Category = "PADO|Raid|Result")
	int32 AcquiredItemCount = 0;

	UPROPERTY(BlueprintReadOnly, Category = "PADO|Raid|Result")
	int32 LostItemCount = 0;
};
