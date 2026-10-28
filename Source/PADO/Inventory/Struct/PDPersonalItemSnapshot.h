#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "PADO/Inventory/PDItemContainer.h"
#include "PDPersonalItemSnapshot.generated.h"

/**
 * 한 플레이어의 개인 물품 상태를 값으로 복사한 것이다. 네트워크 코어가 저장에 쓴다.
 *
 * `UPDInventoryComponent::MakeSnapshot`이 만들고 `ServerApplySnapshot`이 되살린다. 손에 든 장착칸·퀵슬롯
 * 선택은 담지 않는다(되살리면 빈손이다). 퀵슬롯 등록은 담는다. 칸 수·무게 한도는 저장하지 않고 되살릴
 * 때의 컴포넌트 기본 설정과 장착한 가방·조끼의 수납 설정을 따른다.
 *
 * 모든 필드가 UPROPERTY라서 USaveGame의 UPROPERTY로 그대로 저장할 수 있다. 바이트 형식으로 바꿀지,
 * 플레이어를 무엇으로 구별할지는 저장하는 쪽이 정한다.
 */
USTRUCT(BlueprintType)
struct PADO_API FPDPersonalItemSnapshot
{
	GENERATED_BODY()

	/** 형식이 바뀌면 올린다. 되살릴 때 모르는 버전은 거절한다. */
	static constexpr int32 CurrentVersion = 3;
	static bool IsSupportedVersion(int32 InVersion) { return InVersion >= 1 && InVersion <= CurrentVersion; }

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "PD|Inventory|Snapshot")
	int32 Version = CurrentVersion;

	/** 인벤토리(가방) 항목이다. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "PD|Inventory|Snapshot")
	TArray<FPDItemContainerEntry> Inventory;

	/** 무기와 착용 장비의 장착칸 항목이다. 무기의 장전 탄 수와 탄종도 함께 있다. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "PD|Inventory|Snapshot")
	TArray<FPDItemContainerEntry> Equipment;

	/** 퀵슬롯 3~6번(0~3)에 등록한 종류다. 빈 칸은 빈 태그다. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "PD|Inventory|Snapshot")
	TArray<FGameplayTag> Quickslots;

	/** 개인 창고 항목이다. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "PD|Inventory|Snapshot")
	TArray<FPDItemContainerEntry> Stash;

	/** 사망·실패에도 유지되는 개인별 1칸이다. 이전 버전 저장은 빈 주머니로 복원한다. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "PD|Inventory|Snapshot")
	TArray<FPDItemContainerEntry> SafePocket;
};
