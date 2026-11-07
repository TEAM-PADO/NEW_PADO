#include "UI/NPC/PDNPCItemDisplay.h"
#include "Item/Definition/PDItemDefinition.h"
#include "NPC/PDServiceNPC.h"
#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"

APDNPCItemDisplay::APDNPCItemDisplay()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = false;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("DisplayRoot"));
	ItemAnchor = CreateDefaultSubobject<USceneComponent>(TEXT("ItemAnchor"));
	ItemAnchor->SetupAttachment(RootComponent);
	MeshPivot = CreateDefaultSubobject<USceneComponent>(TEXT("MeshPivot"));
	MeshPivot->SetupAttachment(ItemAnchor);
	StaticPreview = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("StaticPreview"));
	StaticPreview->SetupAttachment(MeshPivot);
	SkeletalPreview = CreateDefaultSubobject<USkeletalMeshComponent>(TEXT("SkeletalPreview"));
	SkeletalPreview->SetupAttachment(MeshPivot);
	for (UPrimitiveComponent* Mesh : {static_cast<UPrimitiveComponent*>(StaticPreview), static_cast<UPrimitiveComponent*>(SkeletalPreview)})
	{
		Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Mesh->SetGenerateOverlapEvents(false);
		Mesh->SetCanEverAffectNavigation(false);
		Mesh->SetComponentTickEnabled(false);
	}
}

bool APDNPCItemDisplay::ShowItem(const UPDItemDefinition* Definition)
{
	if (!Definition || (!Definition->Presentation.StaticMesh && !Definition->Presentation.SkeletalMesh)) { ClearItem(); return false; }
	if (DisplayedItem == Definition && !IsHidden()) return true;
	DisplayedItem = Definition;
	const auto& Presentation = Definition->Presentation;
	StaticPreview->SetStaticMesh(Presentation.StaticMesh);
	SkeletalPreview->SetSkeletalMesh(Presentation.SkeletalMesh);
	StaticPreview->SetRelativeTransform(Presentation.MeshRelativeTransform);
	SkeletalPreview->SetRelativeTransform(Presentation.MeshRelativeTransform);
	UPrimitiveComponent* Mesh = Presentation.SkeletalMesh ? static_cast<UPrimitiveComponent*>(SkeletalPreview) : StaticPreview.Get();
	// Normalize the actual bounds instead of assuming weapon/garment origins are centered.
	const FBoxSphereBounds Bounds = Mesh->CalcBounds(Presentation.MeshRelativeTransform);
	const float Scale = FMath::Max(1.f, DisplayDiameter) / FMath::Max(1.f, 2.f * Bounds.BoxExtent.GetMax());
	const FRotator Rotation = ItemRotations.Contains(Definition->ItemId) ? ItemRotations[Definition->ItemId] : DefaultItemRotation;
	const FQuat Orientation = Rotation.Quaternion();
	MeshPivot->SetRelativeTransform(FTransform(Orientation, -Orientation.RotateVector(Bounds.Origin * Scale), FVector(Scale)));
	SetActorHiddenInGame(false);
	RootComponent->SetVisibility(true, true);
	StaticPreview->SetVisibility(Presentation.StaticMesh != nullptr);
	SkeletalPreview->SetVisibility(Presentation.SkeletalMesh != nullptr);
	return true;
}

void APDNPCItemDisplay::ClearItem()
{
	DisplayedItem = nullptr;
	SetActorHiddenInGame(true);
	RootComponent->SetVisibility(false, true);
	StaticPreview->SetStaticMesh(nullptr);
	SkeletalPreview->SetSkeletalMesh(nullptr);
}

void APDNPCItemDisplay::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
#if WITH_EDITORONLY_DATA
	if (GetWorld() && !GetWorld()->IsGameWorld()) { DisplayedItem = nullptr; ShowItem(EditorPreviewItem); return; }
#endif
	ClearItem();
}

void APDNPCItemDisplay::BeginPlay() { Super::BeginPlay(); ClearItem(); }
