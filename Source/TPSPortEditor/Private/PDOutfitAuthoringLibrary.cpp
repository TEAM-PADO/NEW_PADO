#include "PDOutfitAuthoringLibrary.h"
#include "Animation/Skeleton.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "ChaosClothAsset/ClothAsset.h"
#include "ChaosClothAsset/ClothAssetBase.h"
#include "ChaosOutfitAsset/OutfitAsset.h"
#include "Dataflow/DataflowGraph.h"
#include "Dataflow/DataflowInstance.h"
#include "Dataflow/DataflowNode.h"
#include "Dataflow/DataflowObject.h"
#include "Engine/SkeletalMesh.h"
#include "MetaHumanCharacter.h"
#include "MetaHumanCharacterEditorSubsystem.h"
#include "Misc/PackageName.h"
#include "StructUtils/PropertyBag.h"
#include "UObject/Package.h"

namespace
{
	/** Creating over an existing asset would assert in NewObject; callers delete first. */
	UPackage* NewAssetPackage(const FString& AssetPath, FName& OutName)
	{
		OutName = FName(FPackageName::GetLongPackageAssetName(AssetPath));
		UPackage* Package = CreatePackage(*AssetPath);
		if (FindObject<UObject>(Package, *OutName.ToString()))
		{
			UE_LOG(LogTemp, Error, TEXT("PDOutfitAuthoring: %s already exists; delete it first"), *AssetPath);
			return nullptr;
		}
		return Package;
	}

	void FinishNewAsset(UObject* Asset)
	{
		FAssetRegistryModule::AssetCreated(Asset);
		Asset->MarkPackageDirty();
	}
}

FString UPDOutfitAuthoringLibrary::DescribeDataflowVariables(UDataflow* Dataflow)
{
	FString Out;
	const UPropertyBag* Bag = Dataflow ? Dataflow->Variables.GetPropertyBagStruct() : nullptr;
	if (!Bag)
	{
		return Out;
	}
	for (const FPropertyBagPropertyDesc& Desc : Bag->GetPropertyDescs())
	{
		Out += FString::Printf(TEXT("%s|%s|%s|%s\n"), *Desc.Name.ToString(),
			*UEnum::GetValueAsString(Desc.ValueType),
			*UEnum::GetValueAsString(Desc.ContainerTypes.GetFirstContainerType()),
			Desc.ValueTypeObject ? *Desc.ValueTypeObject->GetPathName() : TEXT(""));
	}
	return Out;
}

FString UPDOutfitAuthoringLibrary::DescribeDataflowNodes(UDataflow* Dataflow)
{
	FString Out;
	const TSharedPtr<UE::Dataflow::FGraph, ESPMode::ThreadSafe> Graph = Dataflow ? Dataflow->GetDataflow() : nullptr;
	if (!Graph)
	{
		return Out;
	}
	for (const TSharedPtr<FDataflowNode>& Node : Graph->GetNodes())
	{
		if (Node)
		{
			Out += FString::Printf(TEXT("%s|%s\n"), *Node->GetType().ToString(), *Node->GetName().ToString());
		}
	}
	return Out;
}

int32 UPDOutfitAuthoringLibrary::SetDataflowNodeProperty(UDataflow* Dataflow, FName NodeType, FName PropertyName, const FString& ValueText)
{
	const TSharedPtr<UE::Dataflow::FGraph, ESPMode::ThreadSafe> Graph = Dataflow ? Dataflow->GetDataflow() : nullptr;
	if (!Graph)
	{
		return 0;
	}
	int32 Changed = 0;
	for (const TSharedPtr<FDataflowNode>& Node : Graph->GetNodes())
	{
		const UScriptStruct* Struct = Node && Node->GetType() == NodeType ? Node->TypedScriptStruct() : nullptr;
		const FProperty* Property = Struct ? Struct->FindPropertyByName(PropertyName) : nullptr;
		// The node object is the struct memory (see DATAFLOW_NODE_DEFINE_INTERNAL::NewStructOnScope).
		if (Property && Property->ImportText_InContainer(*ValueText, Node.Get(), nullptr, PPF_None))
		{
			Node->Invalidate();
			++Changed;
		}
	}
	if (Changed > 0)
	{
		Dataflow->MarkPackageDirty();
	}
	return Changed;
}

UChaosClothAssetBase* UPDOutfitAuthoringLibrary::CreateClothOrOutfitAsset(const FString& AssetPath, bool bOutfit)
{
	FName Name;
	UPackage* Package = NewAssetPackage(AssetPath, Name);
	if (!Package)
	{
		return nullptr;
	}
	UClass* Class = bOutfit ? UChaosOutfitAsset::StaticClass() : UChaosClothAsset::StaticClass();
	UChaosClothAssetBase* Asset = NewObject<UChaosClothAssetBase>(Package, Class, Name, RF_Public | RF_Standalone | RF_Transactional);
	FinishNewAsset(Asset);
	return Asset;
}

bool UPDOutfitAuthoringLibrary::RegenerateFromDataflow(UChaosClothAssetBase* Asset, UDataflow* Dataflow, FName Terminal,
	const TMap<FName, UObject*>& ObjectVariables, const TMap<FName, bool>& BoolVariables,
	const TMap<FName, FPDDataflowObjectArray>& ObjectArrayVariables,
	FName SizedSourcesVariable, const TArray<FChaosSizedOutfitSource>& SizedSources, FString& OutError)
{
	OutError.Reset();
	if (!Asset || !Dataflow)
	{
		OutError = TEXT("Asset and Dataflow are required");
		return false;
	}
	Asset->Modify();
	Asset->SetDataflow(Dataflow);
	FDataflowInstance& Instance = Asset->GetDataflowInstance();
	if (!Terminal.IsNone())
	{
		Instance.SetDataflowTerminal(Terminal);
	}
	Instance.SyncVariables();
	FDataflowVariableOverrides& Overrides = Instance.GetVariableOverrides();
	for (const TPair<FName, UObject*>& Pair : ObjectVariables)
	{
		if (!Overrides.OverrideVariableObject(Pair.Key, Pair.Value))
		{
			OutError += FString::Printf(TEXT("Object variable %s rejected. "), *Pair.Key.ToString());
		}
	}
	for (const TPair<FName, bool>& Pair : BoolVariables)
	{
		if (!Overrides.OverrideVariableBool(Pair.Key, Pair.Value))
		{
			OutError += FString::Printf(TEXT("Bool variable %s rejected. "), *Pair.Key.ToString());
		}
	}
	for (const TPair<FName, FPDDataflowObjectArray>& Pair : ObjectArrayVariables)
	{
		if (!Overrides.OverrideVariableObjectArray(Pair.Key, Pair.Value.Objects))
		{
			OutError += FString::Printf(TEXT("Object array variable %s rejected. "), *Pair.Key.ToString());
		}
	}
	if (!SizedSourcesVariable.IsNone() && !Overrides.OverrideVariableStructArray(SizedSourcesVariable, SizedSources))
	{
		OutError += FString::Printf(TEXT("Sized source variable %s rejected. "), *SizedSourcesVariable.ToString());
	}
	if (!OutError.IsEmpty())
	{
		return false;
	}
	const bool bUpdated = Instance.UpdateOwnerAsset(true);
	Asset->MarkPackageDirty();
	if (!bUpdated)
	{
		OutError = TEXT("Dataflow evaluation did not update the asset; see the Dataflow log");
	}
	return bUpdated;
}

USkeletalMesh* UPDOutfitAuthoringLibrary::ExportToSkeletalMeshAsset(UChaosClothAssetBase* Asset, const FString& AssetPath, USkeleton* Skeleton)
{
	FName Name;
	UPackage* Package = Asset ? NewAssetPackage(AssetPath, Name) : nullptr;
	if (!Package)
	{
		return nullptr;
	}
	USkeletalMesh* Mesh = NewObject<USkeletalMesh>(Package, Name, RF_Public | RF_Standalone | RF_Transactional);
	if (!Asset->ExportToSkeletalMesh(*Mesh))
	{
		Mesh->MarkAsGarbage();
		return nullptr;
	}
	if (Skeleton)
	{
		Mesh->SetSkeleton(Skeleton);
	}
	FinishNewAsset(Mesh);
	return Mesh;
}

USkeletalMesh* UPDOutfitAuthoringLibrary::CreateCombinedFaceAndBodyMesh(UMetaHumanCharacter* Character, const FString& AssetPath)
{
	UMetaHumanCharacterEditorSubsystem* Subsystem = UMetaHumanCharacterEditorSubsystem::Get();
	if (!Character || !Subsystem)
	{
		return nullptr;
	}
	if (!Subsystem->IsObjectAddedForEditing(Character) && !Subsystem->TryAddObjectToEdit(Character))
	{
		return nullptr;
	}
	return Subsystem->CreateCombinedFaceAndBodyMesh(Character, AssetPath, true);
}
