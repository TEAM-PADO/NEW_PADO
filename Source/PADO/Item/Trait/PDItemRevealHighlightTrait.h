#pragma once

#include "CoreMinimal.h"
#include "PADO/Item/Trait/PDItemTrait.h"
#include "PDItemRevealHighlightTrait.generated.h"

/**
 * 상자·시체에서 정체가 드러날 때 강조할 "좋은 아이템"에 추가한다.
 *
 * 컨테이너는 이 Trait이 있는 아이템이 드러나면 강조로 알린다. 소리·효과 자산과 지속 시간은
 * 화면 쪽이 정한다. 어떤 아이템을 좋은 아이템으로 볼지는 기획이 정하고 데이터에 붙인다.
 */
UCLASS(EditInlineNew, DefaultToInstanced, meta = (DisplayName = "Reveal Highlight"))
class PADO_API UPDItemRevealHighlightTrait : public UPDItemTrait
{
	GENERATED_BODY()
};
