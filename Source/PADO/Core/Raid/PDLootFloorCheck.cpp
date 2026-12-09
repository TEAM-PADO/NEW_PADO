#include "Core/Raid/PDLootFloorCheck.h"

#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"

namespace PDLootFloor
{
	namespace
	{
		/** @brief 모서리 점을 상자 테두리에서 안쪽으로 들이는 거리와 바닥 아래·위 트레이스 범위(cm)입니다. */
		constexpr double CornerInsetCm = 3.0;
		constexpr double TraceUpCm = 15.0;
		constexpr double TraceDownCm = 40.0;
		constexpr double FloorClearanceCm = 0.5;

		/** @brief 액터 로컬 공간에서 스태틱 메시들을 합친 크기와 바닥 트레이스에 쓸 충돌 설정입니다. */
		struct FFootprint
		{
			FBox LocalBounds = FBox(ForceInit);
			const UStaticMeshComponent* Collision = nullptr;
		};

		FFootprint GetFootprint(const AActor& Box)
		{
			FFootprint Result;
			const FTransform ActorTransform = Box.GetActorTransform();
			TInlineComponentArray<UStaticMeshComponent*> Meshes(&Box);
			for (const UStaticMeshComponent* Mesh : Meshes)
			{
				if (!Mesh || !Mesh->GetStaticMesh() || !Mesh->IsVisible()) continue;
				const FTransform ToActor = Mesh->GetComponentTransform().GetRelativeTransform(ActorTransform);
				Result.LocalBounds += Mesh->GetStaticMesh()->GetBoundingBox().TransformBy(ToActor);
				if (!Result.Collision && Mesh->IsCollisionEnabled()) Result.Collision = Mesh;
			}
			return Result;
		}

		/** @brief 지정한 액터 변환에서 바닥 다섯 점을 트레이스합니다. 상자 바닥 높이(월드)를 돌려줍니다. */
		double TraceProbes(const UWorld& World, const AActor& Box, const FFootprint& Footprint, const FTransform& At, TArray<FProbe, TInlineAllocator<5>>& OutProbes)
		{
			OutProbes.Reset();
			const FBox& B = Footprint.LocalBounds;
			const FVector Scale = At.GetScale3D().GetAbs();
			const double InsetX = FMath::Min(CornerInsetCm / FMath::Max(Scale.X, UE_KINDA_SMALL_NUMBER), B.GetExtent().X * 0.5);
			const double InsetY = FMath::Min(CornerInsetCm / FMath::Max(Scale.Y, UE_KINDA_SMALL_NUMBER), B.GetExtent().Y * 0.5);
			const FVector LocalPoints[5] = {
				FVector(B.Min.X + InsetX, B.Min.Y + InsetY, B.Min.Z),
				FVector(B.Max.X - InsetX, B.Min.Y + InsetY, B.Min.Z),
				FVector(B.Min.X + InsetX, B.Max.Y - InsetY, B.Min.Z),
				FVector(B.Max.X - InsetX, B.Max.Y - InsetY, B.Min.Z),
				FVector(B.GetCenter().X, B.GetCenter().Y, B.Min.Z)};
			double BottomZ = TNumericLimits<double>::Max();
			FVector WorldPoints[5];
			for (int32 I = 0; I < 5; ++I)
			{
				WorldPoints[I] = At.TransformPosition(LocalPoints[I]);
				BottomZ = FMath::Min(BottomZ, WorldPoints[I].Z);
			}
			FCollisionQueryParams Query(SCENE_QUERY_STAT(PDLootFloorProbe), false, &Box);
			const ECollisionChannel Channel = Footprint.Collision ? Footprint.Collision->GetCollisionObjectType() : ECC_WorldDynamic;
			const FCollisionResponseParams Response = Footprint.Collision
				? FCollisionResponseParams(Footprint.Collision->GetCollisionResponseToChannels()) : FCollisionResponseParams::DefaultResponseParam;
			for (const FVector& Point : WorldPoints)
			{
				FProbe Probe;
				FHitResult Hit;
				const FVector Start(Point.X, Point.Y, BottomZ + TraceUpCm);
				const FVector End(Point.X, Point.Y, BottomZ - TraceDownCm);
				if (World.LineTraceSingleByChannel(Hit, Start, End, Channel, Query, Response) && !Hit.bStartPenetrating)
				{
					Probe.bHit = true;
					Probe.Z = Hit.ImpactPoint.Z;
					Probe.NormalZ = Hit.ImpactNormal.Z;
					Probe.bLandscape = Hit.GetComponent() && Hit.GetComponent()->GetClass()->GetName().Contains(TEXT("Landscape"));
					if (const UStaticMeshComponent* Mesh = Cast<UStaticMeshComponent>(Hit.GetComponent()); Mesh && Mesh->GetStaticMesh())
					{
						Probe.bDebris = IsDebrisMeshName(Mesh->GetStaticMesh()->GetName());
					}
				}
				OutProbes.Add(Probe);
			}
			return BottomZ;
		}
	}

	EResult EvaluateProbes(const TConstArrayView<FProbe> Probes, const double BottomZ)
	{
		int32 Hits = 0;
		double MinZ = TNumericLimits<double>::Max();
		double MaxZ = TNumericLimits<double>::Lowest();
		bool bDebris = false;
		bool bAllLandscape = true;
		double MinHitNormalZ = 1.0;
		for (const FProbe& Probe : Probes)
		{
			if (!Probe.bHit) continue;
			++Hits;
			MinZ = FMath::Min(MinZ, Probe.Z);
			MaxZ = FMath::Max(MaxZ, Probe.Z);
			bDebris |= Probe.bDebris;
			bAllLandscape &= Probe.bLandscape;
			MinHitNormalZ = FMath::Min(MinHitNormalZ, Probe.NormalZ);
		}
		const double MaxStep = bAllLandscape ? MaxStepLandscapeCm : MaxStepCm;
		const double MinNormal = bAllLandscape ? MinNormalZLandscape : MinNormalZ;
		if (Hits == 0) return EResult::NoFloor;
		if (bDebris) return EResult::Debris;
		if (Hits < Probes.Num()) return EResult::Floating;
		if (MaxZ - MinZ > MaxStep || MaxZ > BottomZ + MaxStep) return EResult::Uneven;
		if (BottomZ - MinZ > MaxStep) return EResult::Floating;
		if (MinHitNormalZ < MinNormal) return EResult::Steep;
		return EResult::Flat;
	}

	const TCHAR* ToString(const EResult Result)
	{
		switch (Result)
		{
		case EResult::Flat: return TEXT("평평");
		case EResult::NoFloor: return TEXT("바닥없음");
		case EResult::Floating: return TEXT("뜸");
		case EResult::Uneven: return TEXT("울퉁불퉁");
		case EResult::Steep: return TEXT("기울어짐");
		case EResult::Debris: return TEXT("잔해위");
		}
		return TEXT("?");
	}

	bool IsDebrisMeshName(const FString& MeshName)
	{
		static const TCHAR* Keywords[] = {TEXT("rubble"), TEXT("debris"), TEXT("gravel"), TEXT("pile"), TEXT("rock"), TEXT("junk"), TEXT("trash")};
		for (const TCHAR* Keyword : Keywords)
		{
			if (MeshName.Contains(Keyword, ESearchCase::IgnoreCase)) return true;
		}
		return false;
	}

	EResult CheckActorFloor(const UWorld* World, const AActor& Box)
	{
		if (!World) return EResult::NoFloor;
		const FFootprint Footprint = GetFootprint(Box);
		if (!Footprint.LocalBounds.IsValid) return EResult::NoFloor;
		TArray<FProbe, TInlineAllocator<5>> Probes;
		const double BottomZ = TraceProbes(*World, Box, Footprint, Box.GetActorTransform(), Probes);
		return EvaluateProbes(Probes, BottomZ);
	}

	bool MoveToFlatSpot(UWorld* World, AActor& Box, double& OutMovedCm)
	{
		OutMovedCm = 0.0;
		if (!World) return false;
		const FFootprint Footprint = GetFootprint(Box);
		if (!Footprint.LocalBounds.IsValid) return false;
		const FTransform Base = Box.GetActorTransform();
		static constexpr double Distances[] = {0.0, 8.0, 15.0, 25.0, 35.0, 45.0, MaxRelocateCm};
		TArray<FProbe, TInlineAllocator<5>> Probes;
		for (const double Distance : Distances)
		{
			const int32 Steps = Distance > 0.0 ? 8 : 1;
			for (int32 Step = 0; Step < Steps; ++Step)
			{
				const double Angle = Step * UE_DOUBLE_PI / 4.0;
				FTransform At = Base;
				At.AddToTranslation(FVector(FMath::Cos(Angle) * Distance, FMath::Sin(Angle) * Distance, 0.0));
				const double BottomZ = TraceProbes(*World, Box, Footprint, At, Probes);
				double MaxZ = TNumericLimits<double>::Lowest();
				bool bAllHit = true;
				for (const FProbe& Probe : Probes)
				{
					bAllHit &= Probe.bHit;
					if (Probe.bHit) MaxZ = FMath::Max(MaxZ, Probe.Z);
				}
				if (!bAllHit) continue;
				// 이 자리의 가장 높은 바닥 점에 상자 바닥을 맞춘 뒤 다시 판정합니다.
				const double Lift = MaxZ + FloorClearanceCm - BottomZ;
				if (EvaluateProbes(Probes, BottomZ + Lift) != EResult::Flat) continue;
				const FVector Location = At.GetLocation() + FVector(0.0, 0.0, Lift);
				if (World->EncroachingBlockingGeometry(&Box, Location, Base.Rotator())) continue;
				Box.SetActorLocation(Location);
				OutMovedCm = Distance;
				return true;
			}
		}
		return false;
	}
}
