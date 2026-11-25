#include "Core/Raid/PDRaidLootZoneLayout.h"

#include "Inventory/Loot/PDRaidLootDefinition.h"

bool APDRaidLootZoneLayout::IsValidFor(const UPDRaidLootDefinition& Budget) const
{
	TSet<FName> Zones{OuterZoneId};
	for (const FPDRaidLootZoneArea& Area : Areas)
	{
		if (Area.CenterMeters.ContainsNaN() || Area.HalfExtentMeters.ContainsNaN()
			|| Area.HalfExtentMeters.X <= 0.0 || Area.HalfExtentMeters.Y <= 0.0 || Zones.Contains(Area.ZoneId))
		{
			return false;
		}
		Zones.Add(Area.ZoneId);
	}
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
	const FVector2D OffsetMeters = FVector2D(BuildingLocation - Origin) / 100.0;
	for (const FPDRaidLootZoneArea& Area : Areas)
	{
		const FVector2D Delta = OffsetMeters - Area.CenterMeters;
		if (FMath::Abs(Delta.X) <= Area.HalfExtentMeters.X && FMath::Abs(Delta.Y) <= Area.HalfExtentMeters.Y)
		{
			return Area.ZoneId;
		}
	}
	const double DistanceMeters = OffsetMeters.Size();
	for (const FPDRaidLootZoneBoundary& Boundary : Boundaries)
	{
		if (DistanceMeters <= Boundary.MaxDistanceMeters) { return Boundary.ZoneId; }
	}
	return OuterZoneId;
}
