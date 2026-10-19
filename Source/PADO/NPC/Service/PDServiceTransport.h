// Copyright PADO. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "UObject/Interface.h"
#include "NPC/Service/Struct/PDServiceRequest.h"
#include "PDServiceTransport.generated.h"

UINTERFACE(MinimalAPI, meta = (CannotImplementInterfaceInBlueprint))
class UPDServiceTransport : public UInterface
{
	GENERATED_BODY()
};

/**
 * NPC 서비스 요청을 서버로 보내는 쪽입니다(코어 구현). 로컬 플레이어 컨트롤러 또는 그 컴포넌트가 구현합니다.
 * 서버는 처리 뒤 결과(`FPDServiceResult`)를 그 플레이어에게 돌려주고, 클라이언트에서
 * `UPDServiceRequestSubsystem::NotifyResultFor(PlayerController, Result)`를 부릅니다.
 */
class PADO_API IPDServiceTransport
{
	GENERATED_BODY()

public:
	/** 요청을 서버로 보냅니다. 보내지 못했으면 false를 반환하고, 그 요청은 NoConnection으로 끝납니다. */
	virtual bool SendServiceRequest(const FPDServiceRequest& Request) = 0;
};
