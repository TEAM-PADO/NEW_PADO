#pragma once

#include "CoreMinimal.h"
#include "UI/FrontEnd/PDFrontEndWidget.h"
#include "PDMultiplayerWidget.generated.h"

/**
 * 거점 NPC가 여는 멀티플레이 창이다. 방 만들기·방 참가 후 코어가 정거장으로 이동시킨다.
 * 메인 메뉴와 같은 뷰모델과 화면 구성을 쓰고 첫 페이지와 배경만 다르다.
 */
UCLASS(Blueprintable)
class PADO_API UPDMultiplayerWidget : public UPDFrontEndWidget
{
	GENERATED_BODY()
public:
	UPDMultiplayerWidget(const FObjectInitializer& Initializer);
};
