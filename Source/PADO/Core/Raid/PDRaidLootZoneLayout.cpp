#include "Core/Raid/PDRaidLootZoneLayout.h"

#include "Inventory/Loot/PDRaidLootDefinition.h"

bool APDRaidLootZoneLayout::IsValidFor(const UPDRaidLootDefinition& Budget) const
{
	TSet<FName> Zones{OuterZoneId};
	double PreviousDistance = 0.0;
	for (const FPDRaidLootZoneBoundary& Boundary : Boundaries)
	{
		if (!FMath::IsFinite(Boundary.MaxDistanceMeters) || Boundary.MaxDistanceMeters <= PreviousDistance
			|| Zones.Contains(Boundary.ZoneId))
		{
			return false;
		}
		Zones.Add(Boundary.ZoneId);
		PreviousDistance = Boundary.MaxDistanceMeters;
	}
	return !Zones.Contains(NAME_None) && Zones.Num() == Budget.Zones.Num()
		&& !Budget.Zones.ContainsByPredicate([&Zones](const FPDRaidLootZone& Zone) { return !Zones.Contains(Zone.ZoneId); });
}

FName APDRaidLootZoneLayout::ResolveZone(const FVector& BuildingLocation, const FVector& Origin) const
{
	const double DistanceMeters = FVector::Dist2D(BuildingLocation, Origin) / 100.0;
	for (const FPDRaidLootZoneBoundary& Boundary : Boundaries)
	{
		if (DistanceMeters <= Boundary.MaxDistanceMeters) { return Boundary.ZoneId; }
	}
	return OuterZoneId;
}
