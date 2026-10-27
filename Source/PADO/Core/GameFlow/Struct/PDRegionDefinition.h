#pragma once

#include "CoreMinimal.h"
#include "PDRegionDefinition.generated.h"

class UWorld;

/** 맵 이름과 독립적인 지역 정의입니다. 해금 권한은 NPC의 같은 RegionId로 조회합니다. */
USTRUCT(BlueprintType)
struct PADO_API FPDRegionDefinition
{
	GENERATED_BODY()

	/** 저장·NPC 해금과 연결되는 고정 키이며 표시명이나 맵 교체만으로 변경하지 않습니다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	FName RegionId;

	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	FText DisplayName;

	/** 실제 출격할 월드입니다. 미제공 지역은 비워도 됩니다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	TSoftObjectPtr<UWorld> Level;

	/** 출격 전에 서버와 소유 클라이언트가 준비할 필수 자원입니다. 월드 자체나 전체 지역 에셋을 넣지 않습니다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Loading")
	TArray<TSoftObjectPtr<UObject>> RequiredAssets;

	/** @brief Git 외부 공유본이 필요한 배포 자원입니다. 제공 지역의 쿠킹 전에 원본을 검사하며 사전 로딩하지 않습니다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Packaging")
	TArray<TSoftObjectPtr<UObject>> ExternallySharedAssets;

	/** 시작 지역처럼 별도 개인 해금 목록에 없어도 입장할 수 있는 지역입니다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	bool bDefaultUnlocked = false;

	/** 해금과 별개인 콘텐츠 제공 여부입니다. false이면 선택·입장을 거절합니다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	bool bIsAvailable = false;
};
