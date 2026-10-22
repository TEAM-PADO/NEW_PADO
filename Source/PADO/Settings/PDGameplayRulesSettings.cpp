// Copyright PADO. All Rights Reserved.

#include "PADO/Settings/PDGameplayRulesSettings.h"

#include "PADO/AbilitySystem/Rules/PDUserValueRules.h"

UPDGameplayRulesSettings::UPDGameplayRulesSettings()
	: UserValueRules(FSoftObjectPath(TEXT("/Game/PADO/Rules/DA_UserValueRules.DA_UserValueRules")))
{
}
