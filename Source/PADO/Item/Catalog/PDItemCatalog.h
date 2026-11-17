#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "UObject/Object.h"
#include "PDItemCatalog.generated.h"

class UPDItemDefinition;
class UPDItemMagazineTrait;
struct FPDItemInstance;

/**
 * 아이템 종류(ItemId)로 정의를 찾는 불변 목록이다.
 *
 * 인벤토리·저장·네트워크는 정의 대신 ItemId만 다루고, 스택 한도·무게 같은 공유 설정은
 * 여기서 찾는다. 한 번 초기화하면 바꾸지 않는다. 정의 하나라도 잘못됐거나 ItemId가
 * 겹치면 초기화 전체를 거부한다.
 */
UCLASS()
class PADO_API UPDItemCatalog : public UObject
{
	GENERATED_BODY()

public:
	bool Initialize(const TArray<UPDItemDefinition*>& InDefinitions, FString& OutError);

	bool IsInitialized() const { return bInitialized; }

	/** 없으면 nullptr이다. */
	const UPDItemDefinition* FindDefinition(FGameplayTag ItemId) const;

	/**
	 * 인스턴스가 자기 정의와 맞는지다. ID와 수량, 스택 한도, 장전 탄 같은 개체 상태를 본다.
	 * 값을 고치거나 ID를 새로 발급하지 않는다.
	 */
	bool ValidateInstance(const FPDItemInstance& Instance, FString& OutError) const;

	/** 이 종류가 이 탄창 규격의 탄인가. */
	bool IsAmmoFor(FGameplayTag AmmoItemId, const UPDItemMagazineTrait& Magazine) const;

	/** 이 탄창 규격의 탄 정의들이다. 고르는 순서(SelectionOrder), 같으면 ItemId 순이다. */
	TArray<const UPDItemDefinition*> FindAmmoFor(const UPDItemMagazineTrait& Magazine) const;

	/** Smallest compatible weapon magazine; 1 for non-ammunition, 0 for orphan ammunition. */
	int32 FindLootBundleSize(FGameplayTag ItemId) const;

private:
	UPROPERTY()
	TMap<FGameplayTag, TObjectPtr<UPDItemDefinition>> Definitions;

	bool bInitialized = false;
};
