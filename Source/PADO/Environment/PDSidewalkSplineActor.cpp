#include "PDSidewalkSplineActor.h"

#include "Components/SplineComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/Level.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"

namespace
{
	constexpr int32 MaxGeneratedTiles = 4096;
	constexpr int32 MaxWidthCount = 128;
	const FName GeneratedTileTag(TEXT("SidewalkSpline.Generated"));
	const FName BakedTileTag(TEXT("SidewalkSpline.Baked"));
}

APDSidewalkSplineActor::APDSidewalkSplineActor()
{
	PrimaryActorTick.bCanEverTick = false;
	SetReplicates(false);

	TileSpline = CreateDefaultSubobject<USplineComponent>(TEXT("TileSpline"));
	TileSpline->SetMobility(EComponentMobility::Static);
	TileSpline->bInputSplinePointsToConstructionScript = true;
	SetRootComponent(TileSpline);

	TileSource = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("TileSource"));
	TileSource->SetupAttachment(TileSpline);
	TileSource->SetMobility(EComponentMobility::Static);
	TileSource->SetVisibility(false);
	TileSource->SetHiddenInGame(true);
	TileSource->SetCollisionEnabled(ECollisionEnabled::NoCollision);
}

void APDSidewalkSplineActor::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	BuildTiles();
}

#if WITH_EDITOR
void APDSidewalkSplineActor::PostEditUndo()
{
	Super::PostEditUndo();
	BuildTiles();
}
#endif

void APDSidewalkSplineActor::ClearGeneratedTiles()
{
	TInlineComponentArray<UStaticMeshComponent*> Components;
	GetComponents(Components);
	for (UStaticMeshComponent* Component : Components)
	{
		if (Component != TileSource && Component->ComponentHasTag(GeneratedTileTag))
		{
			Component->DestroyComponent();
		}
	}
}

void APDSidewalkSplineActor::BuildTiles()
{
	ClearGeneratedTiles();
	if (!bGenerateTiles || !IsValid(TileSpline) || !IsValid(TileSource)
		|| TileSpline->GetNumberOfSplinePoints() < 2 || !IsValid(TileSource->GetStaticMesh()))
	{
		return;
	}

	UStaticMesh* Mesh = TileSource->GetStaticMesh();
	const FBox Bounds = Mesh->GetBoundingBox();
	const FVector Size = Bounds.GetSize();
	const FVector Scale = TileSource->GetRelativeScale3D();
	const double Length = TileSpline->GetSplineLength();
	if (Size.ContainsNaN() || Scale.ContainsNaN() || Scale.GetMin() <= UE_KINDA_SMALL_NUMBER
		|| Size.X <= UE_KINDA_SMALL_NUMBER || Size.Y <= UE_KINDA_SMALL_NUMBER
		|| !FMath::IsFinite(Length) || Length <= UE_KINDA_SMALL_NUMBER
		|| !FMath::IsFinite(LengthSpacing) || LengthSpacing < 0.0f
		|| !FMath::IsFinite(WidthSpacing) || WidthSpacing < 0.0f
		|| !FMath::IsFinite(HeightOffset) || !FMath::IsFinite(SideOffset) || !FMath::IsFinite(MeshRoll)
		|| WidthCount < 1 || WidthCount > MaxWidthCount)
	{
		return;
	}

	const int32 ForwardAxis = bMeshForwardIsY ? 1 : 0;
	const int32 CrossAxis = bMeshForwardIsY ? 0 : 1;
	const FQuat AxisRotation(FVector::UpVector, bMeshForwardIsY ? -HALF_PI : 0.0f);
	const FQuat ProfileRotation = FQuat(FVector::ForwardVector, FMath::DegreesToRadians(FMath::UnwindDegrees(MeshRoll))) * AxisRotation;
	const FBox ProfileBounds = Bounds.TransformBy(FTransform(ProfileRotation, FVector::ZeroVector, Scale));
	const double MeshLength = Size[ForwardAxis] * Scale[ForwardAxis];
	const double LongStep = LengthSpacing > 0.0f ? LengthSpacing : MeshLength;
	const double CrossStep = WidthSpacing > 0.0f ? WidthSpacing : (MeshRoll == 0.0f ? Size[CrossAxis] * Scale[CrossAxis] : ProfileBounds.GetSize().Y);
	const double RequestedRows = FMath::CeilToDouble(Length / LongStep);
	if (!FMath::IsFinite(MeshLength) || !FMath::IsFinite(LongStep) || !FMath::IsFinite(CrossStep)
		|| LongStep <= UE_KINDA_SMALL_NUMBER || CrossStep <= UE_KINDA_SMALL_NUMBER
		|| !FMath::IsFinite(RequestedRows) || RequestedRows * WidthCount > MaxGeneratedTiles)
	{
		UE_LOG(LogTemp, Warning, TEXT("%s: tile generation exceeds the limit or has invalid spacing. Split the path into shorter actors."), *GetName());
		return;
	}

	const int32 RowCount = static_cast<int32>(RequestedRows);
	for (int32 Row = 0; Row < RowCount; ++Row)
	{
		FVector RowScale = Scale;
		double RowCenterOffset = bUseMeshPivotPlacement ? 0.0 : LongStep * 0.5;
		if (!bUseMeshPivotPlacement && bFitLastRowToSplineEnd && !TileSpline->IsClosedLoop() && Row == RowCount - 1)
		{
			// Anchor the leading edge at its original location, including a custom repeat pitch.
			const double RowStartOffset = (LongStep - MeshLength) * 0.5;
			const double AvailableLength = Length - Row * LongStep - RowStartOffset;
			if (AvailableLength <= UE_KINDA_SMALL_NUMBER)
			{
				continue;
			}
			const double FittedLength = FMath::Min(MeshLength, AvailableLength);
			RowScale[ForwardAxis] *= FittedLength / MeshLength;
			RowCenterOffset = RowStartOffset + FittedLength * 0.5;
		}
		const FVector ScaledCenter = Bounds.GetCenter() * RowScale;
		const FVector PivotToBottomCenter(ScaledCenter.X, ScaledCenter.Y, Bounds.Min.Z * RowScale.Z);
		const FBox RowProfileBounds = Bounds.TransformBy(FTransform(ProfileRotation, FVector::ZeroVector, RowScale));
		const FVector RowProfileCenter = RowProfileBounds.GetCenter();
		const FVector ProfileBottomCenter(RowProfileCenter.X, RowProfileCenter.Y, RowProfileBounds.Min.Z);
		const float Distance = static_cast<float>(Row * LongStep);
		const FVector PathLocation = TileSpline->GetLocationAtDistanceAlongSpline(Distance, ESplineCoordinateSpace::Local);
		const FQuat PathRotation = TileSpline->GetQuaternionAtDistanceAlongSpline(Distance, ESplineCoordinateSpace::Local);
		const FQuat MeshRotation = PathRotation * ProfileRotation;
		for (int32 Column = 0; Column < WidthCount; ++Column)
		{
			const double Across = (Column - (WidthCount - 1) * 0.5) * CrossStep + SideOffset;
			// Preserve the existing zero-roll placement; rolled meshes use their rotated bottom center.
			const FVector BottomOffset = MeshRoll == 0.0f ? MeshRotation.RotateVector(PivotToBottomCenter)
				: PathRotation.RotateVector(ProfileBottomCenter);
			const FVector Location = PathLocation + PathRotation.RotateVector(FVector(RowCenterOffset, Across, HeightOffset))
				- (bUseMeshPivotPlacement ? FVector::ZeroVector : BottomOffset);
			UStaticMeshComponent* Tile = NewObject<UStaticMeshComponent>(this);
			Tile->CreationMethod = EComponentCreationMethod::UserConstructionScript;
			Tile->ComponentTags.Add(GeneratedTileTag);
			Tile->SetMobility(EComponentMobility::Static);
			Tile->SetupAttachment(TileSpline);
			Tile->SetStaticMesh(Mesh);
			for (int32 MaterialIndex = 0; MaterialIndex < TileSource->GetNumMaterials(); ++MaterialIndex)
			{
				Tile->SetMaterial(MaterialIndex, TileSource->GetMaterial(MaterialIndex));
			}
			Tile->SetRelativeTransform(FTransform(MeshRotation, Location, RowScale));
			Tile->SetCollisionProfileName(TEXT("BlockAll"));
			Tile->SetCollisionEnabled(bEnableCollision ? ECollisionEnabled::QueryAndPhysics : ECollisionEnabled::NoCollision);
			Tile->RegisterComponent();
		}
	}
}

void APDSidewalkSplineActor::BakeToIndividualActors()
{
#if WITH_EDITOR
	UWorld* World = GetWorld();
	if (!IsValid(World) || World->WorldType != EWorldType::Editor || !bGenerateTiles)
	{
		return;
	}
	BuildTiles();
	TInlineComponentArray<UStaticMeshComponent*> Components;
	GetComponents(Components);
	TArray<UStaticMeshComponent*> Tiles;
	for (UStaticMeshComponent* Component : Components)
	{
		if (Component->ComponentHasTag(GeneratedTileTag))
		{
			Tiles.Add(Component);
		}
	}
	if (Tiles.IsEmpty())
	{
		return;
	}

	// Use the Engine transaction API without introducing an editor module dependency.
	const bool bHasTransaction = GEngine && GEngine->BeginTransaction(TEXT("SidewalkSpline"),
		NSLOCTEXT("SidewalkSpline", "BakeTiles", "Bake sidewalk to individual actors"), this) != INDEX_NONE;
	Modify();
	World->GetCurrentLevel()->Modify();
	TArray<AStaticMeshActor*> Created;
	const FString Folder = GetFolderPath().ToString();
	const FName BakedFolder(*(Folder.IsEmpty() ? GetActorLabel() + TEXT("_Tiles") : Folder + TEXT("/") + GetActorLabel() + TEXT("_Tiles")));
	for (int32 Index = 0; Index < Tiles.Num(); ++Index)
	{
		UStaticMeshComponent* Tile = Tiles[Index];
		FActorSpawnParameters SpawnParameters;
		SpawnParameters.OverrideLevel = GetLevel();
		SpawnParameters.ObjectFlags |= RF_Transactional;
		SpawnParameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		AStaticMeshActor* Actor = World->SpawnActor<AStaticMeshActor>(AStaticMeshActor::StaticClass(), Tile->GetComponentTransform(), SpawnParameters);
		if (!IsValid(Actor))
		{
			for (AStaticMeshActor* Previous : Created)
			{
				World->DestroyActor(Previous);
			}
			if (bHasTransaction)
			{
				GEngine->EndTransaction();
			}
			return;
		}
		Created.Add(Actor);
		Actor->Modify();
		Actor->Tags.Add(BakedTileTag);
		Actor->SetActorLabel(FString::Printf(TEXT("%s_Tile_%04d"), *GetActorLabel(), Index));
		Actor->SetFolderPath(BakedFolder);
		UStaticMeshComponent* Target = Actor->GetStaticMeshComponent();
		Target->Modify();
		Target->SetMobility(EComponentMobility::Static);
		Target->SetStaticMesh(Tile->GetStaticMesh());
		for (int32 MaterialIndex = 0; MaterialIndex < Tile->GetNumMaterials(); ++MaterialIndex)
		{
			Target->SetMaterial(MaterialIndex, Tile->GetMaterial(MaterialIndex));
		}
		Target->SetCollisionProfileName(Tile->GetCollisionProfileName());
		Target->SetCollisionEnabled(Tile->GetCollisionEnabled());
	}
	bGenerateTiles = false;
	ClearGeneratedTiles();
	MarkPackageDirty();
	if (bHasTransaction)
	{
		GEngine->EndTransaction();
	}
#endif
}
