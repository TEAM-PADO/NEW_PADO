#if WITH_DEV_AUTOMATION_TESTS

#include "PADO/Character/PDClothingMaterialComponent.h"
#include "PADO/Tests/PDTestWorldUtils.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "GameFramework/Actor.h"
#include "Materials/Material.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDClothingMaterialTest,
	"PADO.Character.ClothingMaterials.ApplyAndRestore",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDClothingMaterialTest::RunTest(const FString& Parameters)
{
	FWorldContext* Context = nullptr;
	UWorld* World = PDTestWorldUtils::CreateTestWorld(Context);
	if (!TestNotNull(TEXT("World"), World)) return false;
	AActor* Actor = World->SpawnActor<AActor>();
	USkeletalMeshComponent* Mesh = NewObject<USkeletalMeshComponent>(Actor, TEXT("TestShirt"));
	Actor->AddInstanceComponent(Mesh);
	USkeletalMesh* Asset = NewObject<USkeletalMesh>();
	UMaterial* Base = NewObject<UMaterial>();
	UMaterial* BlueprintOverride = NewObject<UMaterial>();
	UMaterial* Replacement = NewObject<UMaterial>();
	Asset->GetMaterials().Add(FSkeletalMaterial(Base, false, false, TEXT("Fabric")));
	Asset->GetMaterials().Add(FSkeletalMaterial(Base, false, false, TEXT("Trim")));
	Mesh->SetSkeletalMesh(Asset);
	Mesh->SetMaterial(0, BlueprintOverride);
	UPDClothingMaterialComponent* Clothing = NewObject<UPDClothingMaterialComponent>(Actor);
	Actor->AddInstanceComponent(Clothing);
	Clothing->MeshComponentNames.Add(TEXT("UpperBody"), TEXT("TestShirt"));
	Clothing->MeshComponentNames.Add(TEXT("Gloves"), TEXT("MissingGloves"));
	TestTrue(TEXT("등록한 메시를 찾는다."), Clothing->GetClothingMesh(TEXT("UpperBody")) == Mesh);
	TestFalse(TEXT("없는 부위"), Clothing->SetClothingMaterial(TEXT("Unknown"), TEXT("Fabric"), Replacement));
	TestFalse(TEXT("비어 있는 의상"), Clothing->SetClothingMaterial(TEXT("Gloves"), TEXT("Fabric"), Replacement));
	TestFalse(TEXT("없는 슬롯"), Clothing->SetClothingMaterial(TEXT("UpperBody"), TEXT("Unknown"), Replacement));
	TestFalse(TEXT("null 재질"), Clothing->SetClothingMaterial(TEXT("UpperBody"), TEXT("Fabric"), nullptr));
	TestTrue(TEXT("의상 교체"), Clothing->SetClothingMaterial(TEXT("UpperBody"), TEXT("Fabric"), Replacement));
	TestTrue(TEXT("실제 컴포넌트에 적용"), Mesh->GetMaterial(0) == Replacement);
	TestTrue(TEXT("다른 슬롯 보존"), Mesh->GetMaterial(1) == Base);
	Clothing->SetClothingMaterial(TEXT("UpperBody"), TEXT("Fabric"), Base);
	TestTrue(TEXT("재교체 후 원복"), Clothing->ResetClothingMaterial(TEXT("UpperBody"), TEXT("Fabric")));
	TestTrue(TEXT("메시 기본값 대신 기존 BP 오버라이드로 복원"), Mesh->GetMaterial(0) == BlueprintOverride);
	Clothing->SetClothingMaterial(TEXT("UpperBody"), TEXT("Fabric"), Replacement);
	Clothing->SetClothingMaterial(TEXT("UpperBody"), TEXT("Trim"), Replacement);
	Clothing->ResetAllClothingMaterials();
	TestTrue(TEXT("전체 원복"), Mesh->GetMaterial(0) == BlueprintOverride && Mesh->GetMaterial(1) == Base);
	TestTrue(TEXT("공용 메시 애셋 불변"), Asset->GetMaterials()[0].MaterialInterface == Base);
	USkeletalMeshComponent* Pants = NewObject<USkeletalMeshComponent>(Actor, TEXT("TestPants"));
	Actor->AddInstanceComponent(Pants);
	Pants->SetSkeletalMesh(Asset);
	Clothing->MeshComponentNames.Add(TEXT("LowerBody"), TEXT("TestPants"));
	auto& Upper = Clothing->Palettes.Add(TEXT("UpperBody"));
	Upper.Slot = TEXT("Fabric");
	auto& Blue = Upper.Options.AddDefaulted_GetRef();
	Blue.Id = TEXT("Blue");
	Blue.Material = Replacement;
	const FName BeigeId(TEXT("Beige"));
	auto& UpperBeige = Upper.Options.AddDefaulted_GetRef();
	UpperBeige.Id = BeigeId;
	UpperBeige.Material = BlueprintOverride;
	auto& Lower = Clothing->Palettes.Add(TEXT("LowerBody"));
	Lower.Slot = TEXT("Fabric");
	auto& Black = Lower.Options.AddDefaulted_GetRef();
	Black.Id = TEXT("Black");
	Black.Material = BlueprintOverride;
	auto& LowerBeige = Lower.Options.AddDefaulted_GetRef();
	LowerBeige.Id = BeigeId;
	LowerBeige.Material = BlueprintOverride;
	TestTrue(TEXT("Beige matches the Blueprint override on the upper body"), Clothing->IsOptionDefaultMaterial(TEXT("UpperBody"), BeigeId));
	TestFalse(TEXT("Beige stays distinct from the lower body's original material"), Clothing->IsOptionDefaultMaterial(TEXT("LowerBody"), BeigeId));
	TestTrue(TEXT("Resolving legacy Default keeps its saved selection"), Clothing->ResolveSelection({}).Upper.IsNone());
	FPDClothingSelection Selection;
	Selection.Upper = TEXT("Blue");
	Selection.Lower = TEXT("Black");
	Selection.Mask = TEXT("Missing");
	TestTrue(TEXT("메시가 없는 복면은 기본값으로 해석"), Clothing->ResolveSelection(Selection).Mask.IsNone());
	Clothing->ApplySelection(Selection);
	TestTrue(TEXT("상의와 하의에 서로 다른 재질 적용"), Mesh->GetMaterial(0) == Replacement && Pants->GetMaterial(0) == BlueprintOverride);
	TestTrue(TEXT("Another preview color preserves the known upper-body default"), Clothing->IsOptionDefaultMaterial(TEXT("UpperBody"), BeigeId));
	TestFalse(TEXT("A preview material matching Beige is still distinct from the lower-body default"), Clothing->IsOptionDefaultMaterial(TEXT("LowerBody"), BeigeId));
	Selection.Upper = NAME_None;
	Clothing->ApplySelection(Selection);
	TestTrue(TEXT("상의만 기본값으로 되돌리고 하의 유지"), Mesh->GetMaterial(0) == BlueprintOverride && Pants->GetMaterial(0) == BlueprintOverride);
	Clothing->ApplySelection({});
	TestTrue(TEXT("각 메시의 원본 복원"), Mesh->GetMaterial(0) == BlueprintOverride && Pants->GetMaterial(0) == Base);
	Clothing->SetClothingMaterial(TEXT("UpperBody"), TEXT("Fabric"), Replacement);
	USkeletalMesh* ChangedAsset = NewObject<USkeletalMesh>();
	ChangedAsset->GetMaterials().Add(FSkeletalMaterial(Base, false, false, TEXT("Fabric")));
	Mesh->SetSkeletalMesh(ChangedAsset);
	Mesh->SetMaterial(0, Base);
	TestFalse(TEXT("A replaced mesh uses its own original material to match Beige"), Clothing->IsOptionDefaultMaterial(TEXT("UpperBody"), BeigeId));
	Clothing->ResetAllClothingMaterials();
	TestTrue(TEXT("새 메시에는 이전 메시의 재질을 복원하지 않는다."), Mesh->GetMaterial(0) == Base);
	PDTestWorldUtils::DestroyTestWorld(World);
	return true;
}

#endif
