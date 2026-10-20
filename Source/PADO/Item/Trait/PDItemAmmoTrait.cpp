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
	if (!FMath::IsFinite(DamageMultiplier) || DamageMultiplier <= 0.0f)
	{
		OutError = TEXT("Ammo의 DamageMultiplier는 유한한 양수여야 합니다.");
		return false;
	}
	if (Penetration < 0)
	{
		OutError = TEXT("Ammo의 Penetration은 0 이상이어야 합니다.");
		return false;
	}
	return true;
}
