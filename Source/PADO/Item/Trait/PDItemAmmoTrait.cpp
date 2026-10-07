#include "PADO/Item/Trait/PDItemAmmoTrait.h"

bool UPDItemAmmoTrait::Validate(FString& OutError) const
{
	// 규격이 없으면 어느 탄창에도 넣을 수 없다.
	OutError.Reset();
	if (!Caliber.IsValid())
	{
		OutError = TEXT("Ammo의 Caliber가 비어 있습니다.");
		return false;
	}
	return true;
}
