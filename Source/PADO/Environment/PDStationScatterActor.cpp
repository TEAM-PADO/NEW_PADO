#include "Environment/PDStationScatterActor.h"

#include "Engine/StaticMesh.h"
#include "Engine/Texture.h"
#include "Engine/TextureStreamingTypes.h"

void UPDStationScatterComponent::GetStreamingRenderAssetInfo(FStreamingTextureLevelContext& LevelContext,
	TArray<FStreamingRenderAssetPrimitiveInfo>& OutStreamingRenderAssets) const
{
	TArray<FStreamingRenderAssetPrimitiveInfo> BatchAssets;
	Super::GetStreamingRenderAssetInfo(LevelContext, BatchAssets);
	const UStaticMesh* Mesh = GetStaticMesh();
	if (!Mesh || GetInstanceCount() == 0)
	{
		OutStreamingRenderAssets.Append(BatchAssets);
		return;
	}

	// A room-wide foliage bound can enclose the camera even when every piece is distant.
	// Preserve the engine's material/UV data and scale policy; only refine its spatial bounds.
	const float BatchScale = FMath::Max(GetTextureStreamingTransformScale(), UE_SMALL_NUMBER);
	const FBoxSphereBounds MeshBounds = Mesh->GetBounds();
	const FBoxSphereBounds BatchBounds = IsRegistered() ? Bounds : CalcBounds(GetComponentTransform());
	for (const FStreamingRenderAssetPrimitiveInfo& Batch : BatchAssets)
	{
		if (!Cast<UTexture>(Batch.RenderAsset) || !Batch.bAffectedByComponentScale || Batch.TexelFactor <= 0.f)
		{
			OutStreamingRenderAssets.Add(Batch);
			continue;
		}
		for (int32 Index = 0; Index < GetInstanceCount(); ++Index)
		{
			FTransform InstanceTransform;
			if (!GetInstanceTransform(Index, InstanceTransform, true)) continue;
			FStreamingRenderAssetPrimitiveInfo& Piece = OutStreamingRenderAssets.Add_GetRef(Batch);
			Piece.Bounds = MeshBounds.TransformBy(InstanceTransform);
			Piece.TexelFactor *= InstanceTransform.GetMaximumAxisScale() / BatchScale;
			Piece.PackedRelativeBox = PackRelativeBox(BatchBounds.Origin, BatchBounds.BoxExtent,
				Piece.Bounds.Origin, Piece.Bounds.BoxExtent);
		}
	}
}

APDStationScatterActor::APDStationScatterActor()
{
	PrimaryActorTick.bCanEverTick = false;
	Instances = CreateDefaultSubobject<UPDStationScatterComponent>(TEXT("Instances"));
	Instances->SetMobility(EComponentMobility::Static);
	SetRootComponent(Instances);
}
