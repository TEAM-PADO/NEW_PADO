#include "PDStartingPartyHealth.h"

#include "AbilitySystemComponent.h"
#include "Engine/World.h"
#include "PADO/AbilitySystem/Attribute/PDHealthAttributeSet.h"
#include "PADO/Character/PDCharacterBase.h"
#include "PADO/Core/Raid/PDRaidGameState.h"

float FPDPartyHealthMultipliers::Get(const int32 StartingPlayerCount) const
{
	switch (StartingPlayerCount)
	{
	case 2: return TwoPlayers;
	case 3: return ThreePlayers;
	case 4: return FourPlayers;
	default: return 1.0f;
	}
}

void FPDStartingPartyHealth::Bind(APDCharacterBase& Enemy, const FPDPartyHealthMultipliers& Multipliers)
{
	if (!Enemy.HasAuthority() || BoundRaid.IsValid()) return;
	APDRaidGameState* Raid = Enemy.GetWorld()->GetGameState<APDRaidGameState>();
	if (!Raid) return;

	BoundRaid = Raid;
	FGuid RaidId;
	int32 StartingPlayerCount = 0;
	if (Raid->TryGetRaidStartInfo(RaidId, StartingPlayerCount))
	{
		Apply(Enemy, Multipliers.Get(StartingPlayerCount));
		return;
	}

	RaidStartedHandle = Raid->OnRaidStarted().AddWeakLambda(&Enemy,
		[this, &Enemy, Multipliers](const FGuid&, int32 Players)
		{
			Apply(Enemy, Multipliers.Get(Players));
		});
}

void FPDStartingPartyHealth::Unbind()
{
	if (APDRaidGameState* Raid = BoundRaid.Get())
	{
		Raid->OnRaidStarted().Remove(RaidStartedHandle);
	}
	BoundRaid.Reset();
	RaidStartedHandle.Reset();
}

void FPDStartingPartyHealth::Apply(APDCharacterBase& Enemy, const float Multiplier)
{
	if (!Enemy.IsAlive() || !FMath::IsFinite(Multiplier) || Multiplier <= 1.0f) return;
	UAbilitySystemComponent* ASC = Enemy.GetAbilitySystemComponent();
	const UPDHealthAttributeSet* Health = ASC ? ASC->GetSet<UPDHealthAttributeSet>() : nullptr;
	if (!Health || Health->GetMaxHealth() <= 0.0f) return;

	const float HealthRatio = Health->GetHealth() / Health->GetMaxHealth();
	const float NewMaxHealth = ASC->GetNumericAttributeBase(UPDHealthAttributeSet::GetMaxHealthAttribute()) * Multiplier;
	AppliedMultiplier = Multiplier;
	ASC->SetNumericAttributeBase(UPDHealthAttributeSet::GetMaxHealthAttribute(), NewMaxHealth);
	ASC->SetNumericAttributeBase(UPDHealthAttributeSet::GetHealthAttribute(), NewMaxHealth * HealthRatio);
}
