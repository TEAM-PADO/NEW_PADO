// Copyright PADO. All Rights Reserved.
#include "Map/PDMapData.h"

#include "Engine/World.h"
#include "UI/PDUISettings.h"

bool UPDMapData::Solve(FVector& OutU, FVector& OutV) const
{
	if (ReferencePoints.Num() < 3 || ImageSize.X <= 0 || ImageSize.Y <= 0) return false;
	// Normal equations N·U = Σ r·u with r = (x, y, 1). Coordinates are recentred so large world values stay well conditioned.
	FVector2D Mean = FVector2D::ZeroVector;
	for (const FPDMapReferencePoint& Point : ReferencePoints)
	{
		if (Point.World.ContainsNaN() || Point.Pixel.ContainsNaN()) return false;
		Mean += Point.World;
	}
	Mean /= ReferencePoints.Num();
	double N[3][3] = {};
	double BU[3] = {};
	double BV[3] = {};
	for (const FPDMapReferencePoint& Point : ReferencePoints)
	{
		const double R[3] = {Point.World.X - Mean.X, Point.World.Y - Mean.Y, 1.0};
		for (int32 Row = 0; Row < 3; ++Row)
		{
			for (int32 Col = 0; Col < 3; ++Col) N[Row][Col] += R[Row] * R[Col];
			BU[Row] += R[Row] * Point.Pixel.X;
			BV[Row] += R[Row] * Point.Pixel.Y;
		}
	}
	const double Det = N[0][0] * (N[1][1] * N[2][2] - N[1][2] * N[2][1]) - N[0][1] * (N[1][0] * N[2][2] - N[1][2] * N[2][0])
		+ N[0][2] * (N[1][0] * N[2][1] - N[1][1] * N[2][0]);
	// Points on one line (or the same spot) cannot fix a rotation and scale. Relative test: entries are squared centimetres.
	if (FMath::Abs(Det) <= 1e-9 * FMath::Max(N[0][0] * N[1][1] * N[2][2], 1e-12)) return false;
	double Inv[3][3];
	Inv[0][0] = (N[1][1] * N[2][2] - N[1][2] * N[2][1]) / Det;
	Inv[0][1] = (N[0][2] * N[2][1] - N[0][1] * N[2][2]) / Det;
	Inv[0][2] = (N[0][1] * N[1][2] - N[0][2] * N[1][1]) / Det;
	Inv[1][0] = (N[1][2] * N[2][0] - N[1][0] * N[2][2]) / Det;
	Inv[1][1] = (N[0][0] * N[2][2] - N[0][2] * N[2][0]) / Det;
	Inv[1][2] = (N[0][2] * N[1][0] - N[0][0] * N[1][2]) / Det;
	Inv[2][0] = (N[1][0] * N[2][1] - N[1][1] * N[2][0]) / Det;
	Inv[2][1] = (N[0][1] * N[2][0] - N[0][0] * N[2][1]) / Det;
	Inv[2][2] = (N[0][0] * N[1][1] - N[0][1] * N[1][0]) / Det;
	double U[3];
	double V[3];
	for (int32 Row = 0; Row < 3; ++Row)
	{
		U[Row] = Inv[Row][0] * BU[0] + Inv[Row][1] * BU[1] + Inv[Row][2] * BU[2];
		V[Row] = Inv[Row][0] * BV[0] + Inv[Row][1] * BV[1] + Inv[Row][2] * BV[2];
	}
	// Undo the recentring: u = U0·(x - mx) + U1·(y - my) + U2.
	OutU = FVector(U[0], U[1], U[2] - U[0] * Mean.X - U[1] * Mean.Y);
	OutV = FVector(V[0], V[1], V[2] - V[0] * Mean.X - V[1] * Mean.Y);
	if (bFlipVertically)
	{
		OutV = FVector(-OutV.X, -OutV.Y, ImageSize.Y - OutV.Z);
	}
	const double Linear = OutU.X * OutV.Y - OutU.Y * OutV.X;
	return FMath::Abs(Linear) > UE_DOUBLE_SMALL_NUMBER;
}

bool UPDMapData::IsValidMap() const
{
	FVector U;
	FVector V;
	return Solve(U, V);
}

bool UPDMapData::WorldToImage(const FVector2D& World, FVector2D& OutPixel) const
{
	FVector U;
	FVector V;
	if (!Solve(U, V)) return false;
	OutPixel = FVector2D(U.X * World.X + U.Y * World.Y + U.Z, V.X * World.X + V.Y * World.Y + V.Z);
	return true;
}

bool UPDMapData::ImageToWorld(const FVector2D& Pixel, FVector2D& OutWorld) const
{
	FVector U;
	FVector V;
	if (!Solve(U, V)) return false;
	const double Det = U.X * V.Y - U.Y * V.X;
	const double DU = Pixel.X - U.Z;
	const double DV = Pixel.Y - V.Z;
	OutWorld = FVector2D((DU * V.Y - U.Y * DV) / Det, (U.X * DV - DU * V.X) / Det);
	return true;
}

FVector2D UPDMapData::WorldDirectionToImage(const FVector2D& Direction) const
{
	FVector U;
	FVector V;
	if (!Solve(U, V)) return FVector2D(0.f, -1.f);
	return FVector2D(U.X * Direction.X + U.Y * Direction.Y, V.X * Direction.X + V.Y * Direction.Y).GetSafeNormal();
}

bool UPDMapData::ContainsWorld(const FVector2D& World) const
{
	FVector2D Pixel;
	return !World.ContainsNaN() && WorldToImage(World, Pixel)
		&& Pixel.X >= 0.0 && Pixel.Y >= 0.0 && Pixel.X <= ImageSize.X && Pixel.Y <= ImageSize.Y;
}

const UPDMapData* UPDMapData::FindForWorld(const UWorld* World)
{
	if (!World) return nullptr;
	const FString Package = UWorld::RemovePIEPrefix(World->GetOutermost()->GetName());
	for (const TSoftObjectPtr<UPDMapData>& Entry : GetDefault<UPDUISettings>()->Maps)
	{
		const UPDMapData* Map = Entry.LoadSynchronous();
		if (Map && Map->Level.ToSoftObjectPath().GetLongPackageName() == Package) return Map;
	}
	return nullptr;
}
