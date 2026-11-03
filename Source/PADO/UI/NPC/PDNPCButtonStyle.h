// Copyright PADO. All Rights Reserved.
#pragma once

#include "CommonButtonBase.h"
#include "PDNPCButtonStyle.generated.h"

/** 캠프 NPC 화면의 목록·탭·보조 버튼. 블루프린트에서 상속해 세부 스타일을 조정할 수 있다. */
UCLASS(Blueprintable)
class PADO_API UPDNPCButtonStyle : public UCommonButtonStyle
{
	GENERATED_BODY()
public:
	UPDNPCButtonStyle();
};

/** NPC 화면의 주요 실행 버튼. */
UCLASS(Blueprintable)
class PADO_API UPDNPCPrimaryButtonStyle : public UPDNPCButtonStyle
{
	GENERATED_BODY()
public:
	UPDNPCPrimaryButtonStyle();
};
