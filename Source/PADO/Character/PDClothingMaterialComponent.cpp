#include "PADO/Character/PDClothingMaterialComponent.h"

#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "GameFramework/Actor.h"
#include "Materials/MaterialInterface.h"

UPDClothingMaterialComponent::UPDClothingMaterialComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
}

const TPair<FName, UPDClothingMaterialComponent::FSelectionField> UPDClothingMaterialComponent::Parts[] = {
	{TEXT("UpperBody"), &FPDClothingSelection::Upper}, {TEXT("LowerBody"), &FPDClothingSelection::Lower},
	{TEXT("Mask"), &FPDClothingSelection::Mask}, {TEXT("Gloves"), &FPDClothingSelection::Gloves}
};

const FPDClothingMaterialPalette* UPDClothingMaterialComponent::GetPalette(FName Part) const
{
	const FPDClothingMaterialPalette* Palette = Palettes.Find(Part);
	const USkeletalMeshComponent* Mesh = Palette ? GetClothingMesh(Part) : nullptr;
	return Mesh && !Palette->Slot.IsNone() && Mesh->GetMaterialIndex(Palette->Slot) != INDEX_NONE ? Palette : nullptr;
}

bool UPDClothingMaterialComponent::IsOptionDefaultMaterial(FName Part, FName OptionId) const
{
	const auto* Palette = Palettes.Find(Part);
	const auto* Mesh = Palette ? GetClothingMesh(Part) : nullptr;
	const int32 Index = Mesh && !Palette->Slot.IsNone() ? Mesh->GetMaterialIndex(Palette->Slot) : INDEX_NONE;
	if (Index == INDEX_NONE || OptionId.IsNone()) return false;

	const auto* Option = Palette->Options.FindByPredicate([OptionId](const auto& Entry) { return Entry.Id == OptionId; });
	if (!Option || !Option->Material) return false;

	const int32 OriginalIndex = FindOriginalMaterialIndex(*Mesh, Index);
	const UMaterialInterface* DefaultMaterial = OriginalIndex == INDEX_NONE
		? Mesh->GetMaterial(Index) : OriginalMaterials[OriginalIndex].Material.Get();
	return Option->Material.Get() == DefaultMaterial;
}

FPDClothingSelection UPDClothingMaterialComponent::ResolveSelection(const FPDClothingSelection& Selection) const
{
	FPDClothingSelection Resolved;
	for (const auto& [Part, Field] : Parts)
	{
		const FName Id = Selection.*Field;
		const auto* Palette = Id.IsNone() ? nullptr : GetPalette(Part);
		if (Palette && Palette->Options.ContainsByPredicate([Id](const auto& Option) { return Option.Id == Id && Option.Material; }))
			Resolved.*Field = Id;
	}
	return Resolved;
}

void UPDClothingMaterialComponent::ApplySelection(const FPDClothingSelection& Selection)
{
	for (const auto& [Part, Field] : Parts)
	{
		const auto* Palette = GetPalette(Part);
		if (!Palette) continue;
		const FName Id = Selection.*Field;
		const auto* Option = Id.IsNone() ? nullptr : Palette->Options.FindByPredicate([Id](const auto& Entry) { return Entry.Id == Id; });
		if (Option && Option->Material) SetClothingMaterial(Part, Palette->Slot, Option->Material);
		else ResetClothingMaterial(Part, Palette->Slot);
	}
}

TArray<FName> UPDClothingMaterialComponent::GetClothingParts() const
{
	TArray<FName> Names;
	MeshComponentNames.GetKeys(Names);
	return Names;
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
	if (FindOriginalMaterialIndex(*Mesh, Index) == INDEX_NONE)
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
	const int32 OriginalIndex = FindOriginalMaterialIndex(*Mesh, Index);
	if (OriginalIndex == INDEX_NONE)
	{
		return false;
	}
	Mesh->SetMaterial(Index, OriginalMaterials[OriginalIndex].Material);
	OriginalMaterials.RemoveAtSwap(OriginalIndex);
	return true;
}

int32 UPDClothingMaterialComponent::FindOriginalMaterialIndex(const USkeletalMeshComponent& Mesh, int32 MaterialIndex) const
{
	return OriginalMaterials.IndexOfByPredicate([&Mesh, MaterialIndex](const FPDClothingOriginalMaterial& Entry)
	{
		return Entry.Mesh == &Mesh && Entry.MeshAsset == Mesh.GetSkeletalMeshAsset() && Entry.MaterialIndex == MaterialIndex;
	});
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
