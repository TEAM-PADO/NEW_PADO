// Copyright PADO. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Engine/NetSerialization.h"
#include "PDMapPingComponent.generated.h"

class APlayerController;

/**
 * 플레이어 컨트롤러에 붙는 지도 핑 요청 창구입니다(L-06). 클라이언트는 자기 핑 찍기·취소만 요청하고,
 * 서버가 `APDMapPingState`에서 참가자·지도 범위를 확인해 파티에 복제합니다. 다른 사람의 핑은 바꿀 수 없습니다.
 */
UCLASS()
class PADO_API UPDMapPingComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UPDMapPingComponent();

	/** 내 핑을 Location에 찍습니다. 이미 있으면 옮깁니다. */
	void RequestPing(const FVector& Location);
	/** 내 핑을 지웁니다. */
	void RequestClearPing();

	static UPDMapPingComponent* Find(const APlayerController* PlayerController);

protected:
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	UFUNCTION(Server, Reliable)
	void ServerSetPing(FVector_NetQuantize Location);
	UFUNCTION(Server, Reliable)
	void ServerClearPing();
};
