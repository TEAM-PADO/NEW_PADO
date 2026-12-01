#include "PADO/Item/Trait/PDItemMagazineVisualTrait.h"

bool UPDItemMagazineVisualTrait::Validate(FString& OutError) const
{
	OutError.Reset();
	if (HandMagazineMesh.IsNull())
	{
		OutError = TEXT("Magazine Visual에 HandMagazineMesh가 필요합니다.");
		return false;
	}
	if (MagazineBoneName.IsNone() || HandSocketName.IsNone())
	{
		OutError = TEXT("Magazine Visual에 MagazineBoneName과 HandSocketName이 필요합니다.");
		return false;
	}
	return true;
}
