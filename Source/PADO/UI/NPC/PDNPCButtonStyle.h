// Copyright PADO. All Rights Reserved.
#pragma once

#include "CommonButtonBase.h"
#include "PDNPCButtonStyle.generated.h"

/** Base type used by the NPC Common Button Style Blueprints. */
UCLASS(Blueprintable)
class PADO_API UPDNPCButtonStyle : public UCommonButtonStyle
{
	GENERATED_BODY()
};

/** NPC 화면의 주요 실행 버튼. */
UCLASS(Blueprintable)
class PADO_API UPDNPCPrimaryButtonStyle : public UPDNPCButtonStyle
{
	GENERATED_BODY()
};
