#include "Tutorial/PDFractureToolLibrary.h"

#include "Engine/StaticMesh.h"
#include "FractureEngineFracturing.h"
#include "GeometryCollection/Facades/CollectionTransformSelectionFacade.h"
#include "GeometryCollection/GeometryCollection.h"
#include "GeometryCollection/GeometryCollectionEngineConversion.h"
#include "GeometryCollection/GeometryCollectionObject.h"
#include "GeometryCollection/ManagedArrayCollection.h"
#include "Materials/MaterialInterface.h"

int32 UPDFractureToolLibrary::FractureStaticMeshInto(
	UGeometryCollection* Target,
	UStaticMesh* SourceMesh,
	const int32 SiteCount,
	const int32 RandomSeed)
{
	if (!Target || !SourceMesh || SiteCount < 2)
	{
		return -1;
	}

	// 엔진 StaticMeshToCollection 노드와 같은 설정으로 메시를 컬렉션으로 바꾼다.
	FManagedArrayCollection Collection;
	TArray<TObjectPtr<UMaterialInterface>> Materials;
	TArray<FGeometryCollectionAutoInstanceMesh> InstancedMeshes;
	FGeometryCollectionEngineConversion::ConvertStaticMeshToGeometryCollection(
		SourceMesh,
		FTransform::Identity,
		Collection,
		Materials,
		InstancedMeshes,
		/*bSetInternalFromMaterialIndex*/ true,
		/*bSplitComponents*/ false);

	const GeometryCollection::Facades::FCollectionTransformSelectionFacade SelectionFacade(Collection);
	FDataflowTransformSelection Selection;
	Selection.InitializeFromCollection(Collection, false);
	Selection.SetFromArray(SelectionFacade.SelectAll());
	if (!Selection.AnySelected())
	{
		return -1;
	}

	// 엔진 UniformFracture 노드의 기본값이다. 조각 수와 시드만 인자로 바꾼다.
	FUniformFractureSettings Settings;
	Settings.Transform = FTransform::Identity;
	Settings.MinVoronoiSites = SiteCount;
	Settings.MaxVoronoiSites = SiteCount;
	Settings.InternalMaterialID = 0;
	Settings.RandomSeed = RandomSeed;
	Settings.ChanceToFracture = 1.0f;
	Settings.GroupFracture = true;
	Settings.SplitIslands = true;
	Settings.CloseVertexDistance = 0.001;
	Settings.VertexToSurfaceBridgeDistance = 0.0;
	Settings.Grout = 0.0f;
	Settings.NoiseSettings.Amplitude = 0.0f;
	Settings.NoiseSettings.Frequency = 0.1f;
	Settings.NoiseSettings.Persistence = 0.5f;
	Settings.NoiseSettings.Lacunarity = 2.0f;
	Settings.NoiseSettings.Octaves = 4;
	Settings.NoiseSettings.PointSpacing = 10.0f;
	Settings.AddSamplesForCollision = false;
	Settings.CollisionSampleSpacing = 50.0f;

	const int32 FirstNewGeometry = FFractureEngineFracturing::UniformFracture(Collection, Selection, Settings);
	if (FirstNewGeometry == INDEX_NONE)
	{
		return -1;
	}

	TArray<UMaterialInterface*> MaterialPointers;
	MaterialPointers.Reserve(Materials.Num());
	for (const TObjectPtr<UMaterialInterface>& Material : Materials)
	{
		MaterialPointers.Add(Material.Get());
	}

	// 엔진 GeometryCollectionTerminal 노드와 같은 방식으로 애셋에 기록한다.
	Target->Modify();
	// UGeometryCollection::SetDataflowAsset은 모듈 밖으로 내보내지 않아 인스턴스에서 직접 끊는다.
	Target->GetDataflowInstance().SetDataflowAsset(nullptr);
	Target->ResetFrom(Collection, MaterialPointers, /*bHasInternalMaterials*/ false);
	Target->SetAutoInstanceMeshes(InstancedMeshes);
	Target->RebuildRenderData();
	Target->MarkPackageDirty();

	return Collection.NumElements(FGeometryCollection::GeometryGroup) - FirstNewGeometry;
}
