#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "PDItemCatalogSubsystem.generated.h"

class UPDItemCatalog;

/**
 * 게임 인스턴스마다 하나의 아이템 카탈로그를 만든다.
 *
 * 시작할 때 Asset Manager의 `Item` 정의를 모두 불러온다. 정의 객체만 동기로 불러오고
 * 아이콘·메시 같은 무거운 에셋은 정의가 가리키기만 한다. 정의 하나라도 불러오지 못하거나
 * 잘못됐으면 일부만 남겨 쓰지 않고 카탈로그를 비운다(GetCatalog가 nullptr).
 * 서버와 클라이언트가 각자 같은 목록을 만들어 쓴다.
 */
UCLASS()
class PADO_API UPDItemCatalogSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;

	/** 준비되지 않았거나 정의가 잘못됐으면 nullptr이다. */
	UPDItemCatalog* GetCatalog() const { return Catalog; }

	/** WorldContext가 속한 게임 인스턴스의 카탈로그다. 없으면 nullptr이다. */
	static UPDItemCatalog* GetCatalog(const UObject* WorldContextObject);

private:
	UPROPERTY()
	TObjectPtr<UPDItemCatalog> Catalog;
};
