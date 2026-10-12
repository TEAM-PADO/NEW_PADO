#include "PADO/Item/Catalog/PDItemCatalogSubsystem.h"

#include "Engine/AssetManager.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "PADO/Item/Catalog/PDItemCatalog.h"
#include "PADO/Item/Definition/PDItemDefinition.h"

DEFINE_LOG_CATEGORY_STATIC(LogPDItemCatalog, Log, All);

void UPDItemCatalogSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	UAssetManager* AssetManager = UAssetManager::GetIfInitialized();
	if (!AssetManager)
	{
		UE_LOG(LogPDItemCatalog, Error, TEXT("Asset Manager가 없어 아이템 카탈로그를 만들지 못했습니다."));
		return;
	}

	TArray<FPrimaryAssetId> AssetIds;
	AssetManager->GetPrimaryAssetIdList(UPDItemDefinition::PrimaryAssetType, AssetIds);

	TArray<UPDItemDefinition*> Definitions;
	for (const FPrimaryAssetId& AssetId : AssetIds)
	{
		UPDItemDefinition* Definition =
			Cast<UPDItemDefinition>(AssetManager->GetPrimaryAssetPath(AssetId).TryLoad());
		if (!Definition)
		{
			UE_LOG(
				LogPDItemCatalog,
				Error,
				TEXT("아이템 정의 '%s'를 불러오지 못해 카탈로그를 비웁니다."),
				*AssetId.ToString());
			return;
		}
		Definitions.Add(Definition);
	}

	UPDItemCatalog* NewCatalog = NewObject<UPDItemCatalog>(this);
	FString Error;
	if (!NewCatalog->Initialize(Definitions, Error))
	{
		UE_LOG(LogPDItemCatalog, Error, TEXT("아이템 카탈로그를 만들지 못했습니다: %s"), *Error);
		return;
	}

	Catalog = NewCatalog;
	UE_LOG(LogPDItemCatalog, Log, TEXT("아이템 정의 %d개로 카탈로그를 만들었습니다."), Definitions.Num());
}

UPDItemCatalog* UPDItemCatalogSubsystem::GetCatalog(const UObject* WorldContextObject)
{
	const UWorld* World = WorldContextObject ? WorldContextObject->GetWorld() : nullptr;
	const UGameInstance* GameInstance = World ? World->GetGameInstance() : nullptr;
	const UPDItemCatalogSubsystem* Subsystem =
		GameInstance ? GameInstance->GetSubsystem<UPDItemCatalogSubsystem>() : nullptr;
	return Subsystem ? Subsystem->GetCatalog() : nullptr;
}
