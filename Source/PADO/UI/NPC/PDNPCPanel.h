// Copyright PADO. All Rights Reserved.
#pragma once

#include "Components/Border.h"
#include "PDNPCPanel.generated.h"

/** 캠프 NPC 화면의 선명한 패널. 위젯 블루프린트에서도 재사용할 수 있다. */
UCLASS(Blueprintable)
class PADO_API UPDNPCPanel : public UBorder
{
	GENERATED_BODY()
public:
	UPDNPCPanel();
};
