#include "PDZombieBalanceData.h"

#include "UObject/SoftObjectPtr.h"

DEFINE_LOG_CATEGORY_STATIC(LogPDZombieBalance, Log, All);

namespace PDZombieBalance
{
	const UPDZombieBalanceData* Override = nullptr;
}

const TCHAR* UPDZombieBalanceData::AssetPath = TEXT("/Game/PADO/AI/BluePrints/Zombie/DA_ZombieBalance.DA_ZombieBalance");

int32 FPDZombiePlayerCountValues::Get(const int32 PlayerCount) const
{
	const int32 Values[] = {OnePlayer, TwoPlayers, ThreePlayers, FourPlayers};
	return FMath::Max(0, Values[FMath::Clamp(PlayerCount, 1, 4) - 1]);
}

float UPDZombieBalanceData::GetWarningLeadSeconds() const
{
	return FMath::Clamp(WarningLeadSeconds, 0.0f, FMath::Min(FirstDispatchDelay, DispatchInterval));
}

const UPDZombieBalanceData& UPDZombieBalanceData::Get()
{
	if (PDZombieBalance::Override) return *PDZombieBalance::Override;
	static const TSoftObjectPtr<UPDZombieBalanceData> Asset{FSoftObjectPath(AssetPath)};
	if (const UPDZombieBalanceData* Loaded = Asset.LoadSynchronous()) return *Loaded;
	static bool bWarned = false;
	if (!bWarned)
	{
		bWarned = true;
		UE_LOG(LogPDZombieBalance, Warning, TEXT("%s not found; using code defaults."), AssetPath);
	}
	return *GetDefault<UPDZombieBalanceData>();
}

void UPDZombieBalanceData::SetOverride(const UPDZombieBalanceData* Data)
{
	PDZombieBalance::Override = Data;
}
