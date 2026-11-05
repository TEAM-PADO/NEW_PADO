#include "PADO/Character/PDClothingMaterialComponent.h"

#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "GameFramework/Actor.h"
#include "Materials/MaterialInterface.h"

UPDClothingMaterialComponent::UPDClothingMaterialComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
}

TArray<FName> UPDClothingMaterialComponent::GetClothingParts() const
{
	TArray<FName> Parts;
	MeshComponentNames.GetKeys(Parts);
	return Parts;
}

USkeletalMeshComponent* UPDClothingMaterialComponent::GetClothingMesh(FName Part) const
{
	const FName* ComponentName = MeshComponentNames.Find(Part);
	const AActor* Owner = GetOwner();
	if (!Owner || !ComponentName || ComponentName->IsNone())
	{
		return nullptr;
	}

	TInlineComponentArray<USkeletalMeshComponent*> Meshes(Owner);
	for (USkeletalMeshComponent* Mesh : Meshes)
	{
		if (IsValid(Mesh) && Mesh->GetFName() == *ComponentName && Mesh->GetSkeletalMeshAsset())
		{
			return Mesh;
		}
	}
	return nullptr;
}

bool UPDClothingMaterialComponent::SetClothingMaterial(
	FName Part, FName MaterialSlot, UMaterialInterface* Material)
{
	USkeletalMeshComponent* Mesh = GetClothingMesh(Part);
	const int32 Index = Mesh && !MaterialSlot.IsNone() ? Mesh->GetMaterialIndex(MaterialSlot) : INDEX_NONE;
	if (!IsValid(Material) || Index == INDEX_NONE)
	{
		return false;
	}

	// 메시를 교체한 뒤 남은 기록은 새 메시의 원본으로 사용할 수 없다.
	OriginalMaterials.RemoveAll([Mesh](const FPDClothingOriginalMaterial& Entry)
	{
		return !IsValid(Entry.Mesh) || (Entry.Mesh == Mesh && Entry.MeshAsset != Mesh->GetSkeletalMeshAsset());
	});
	if (!OriginalMaterials.ContainsByPredicate([Mesh, Index](const FPDClothingOriginalMaterial& Entry)
	{
		return Entry.Mesh == Mesh && Entry.MaterialIndex == Index;
	}))
	{
		FPDClothingOriginalMaterial& Original = OriginalMaterials.AddDefaulted_GetRef();
		Original.Mesh = Mesh;
		Original.MeshAsset = Mesh->GetSkeletalMeshAsset();
		Original.MaterialIndex = Index;
		Original.Material = Mesh->GetMaterial(Index);
	}
	Mesh->SetMaterial(Index, Material);
	return true;
}

bool UPDClothingMaterialComponent::ResetClothingMaterial(FName Part, FName MaterialSlot)
{
	USkeletalMeshComponent* Mesh = GetClothingMesh(Part);
	const int32 Index = Mesh && !MaterialSlot.IsNone() ? Mesh->GetMaterialIndex(MaterialSlot) : INDEX_NONE;
	if (Index == INDEX_NONE)
	{
		return false;
	}
	const int32 OriginalIndex = OriginalMaterials.IndexOfByPredicate([Mesh, Index](const FPDClothingOriginalMaterial& Entry)
	{
		return Entry.Mesh == Mesh && Entry.MeshAsset == Mesh->GetSkeletalMeshAsset() && Entry.MaterialIndex == Index;
	});
	if (OriginalIndex == INDEX_NONE)
	{
		return false;
	}
	Mesh->SetMaterial(Index, OriginalMaterials[OriginalIndex].Material);
	OriginalMaterials.RemoveAtSwap(OriginalIndex);
	return true;
}

void UPDClothingMaterialComponent::ResetAllClothingMaterials()
{
	for (const FPDClothingOriginalMaterial& Original : OriginalMaterials)
	{
		if (IsValid(Original.Mesh) && Original.Mesh->GetSkeletalMeshAsset() == Original.MeshAsset)
		{
			Original.Mesh->SetMaterial(Original.MaterialIndex, Original.Material);
		}
	}
	OriginalMaterials.Reset();
}
