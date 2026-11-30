#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Character/Struct/PDClothingSelection.h"
#include "PDClothingMaterialComponent.generated.h"

class UMaterialInterface;
class USkeletalMesh;
class USkeletalMeshComponent;

USTRUCT(BlueprintType)
struct FPDClothingMaterialOption
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere) FName Id;
	UPROPERTY(EditAnywhere) FText Label;
	UPROPERTY(EditAnywhere) FLinearColor Swatch = FLinearColor::White;
	UPROPERTY(EditAnywhere) TObjectPtr<UMaterialInterface> Material;
};

USTRUCT(BlueprintType)
struct FPDClothingMaterialPalette
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere) FName Slot;
	UPROPERTY(EditAnywhere) TArray<FPDClothingMaterialOption> Options;
};

/** 이 컴포넌트가 처음 교체하기 직전의 재질이다. BP의 기본 재질 오버라이드도 보존한다. */
USTRUCT()
struct FPDClothingOriginalMaterial
{
	GENERATED_BODY()

	UPROPERTY() TObjectPtr<USkeletalMeshComponent> Mesh;
	UPROPERTY() TObjectPtr<USkeletalMesh> MeshAsset;
	UPROPERTY() TObjectPtr<UMaterialInterface> Material;
	int32 MaterialIndex = INDEX_NONE;
};

/**
 * 캐릭터 BP에 지정한 의상 부위의 재질 교체 경로다. 메시·공용 Material 애셋은 수정하지 않는다.
 * 로컬 외형 API이며 UI, 저장, 네트워크 권한·복제 정책은 호출하는 시스템이 담당한다.
 */
UCLASS(ClassGroup = (PD), meta = (BlueprintSpawnableComponent, DisplayName = "의상 머티리얼 (Clothing Materials)"))
class PADO_API UPDClothingMaterialComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UPDClothingMaterialComponent();

	/**
	 * 부위 식별자 → 이 액터의 SkeletalMeshComponent 이름. 예: UpperBody → SkeletalMesh1.
	 * 캐릭터 BP의 ClothingMaterials에서 지정한다. 없는 부위나 메시가 비어 있는 부위는 적용하지 않는다.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "PD|Clothing",
		meta = (DisplayName = "의상 부위와 메시 이름 (Mesh Component Names)"))
	TMap<FName, FName> MeshComponentNames;

	UPROPERTY(EditDefaultsOnly, Category = "PADO|Clothing")
	TMap<FName, FPDClothingMaterialPalette> Palettes;

	using FSelectionField = FName FPDClothingSelection::*;
	static const TPair<FName, FSelectionField> Parts[4];

	const FPDClothingMaterialPalette* GetPalette(FName Part) const;
	/** Compares an option to the material on this part before any clothing changes. */
	bool IsOptionDefaultMaterial(FName Part, FName OptionId) const;
	FPDClothingSelection ResolveSelection(const FPDClothingSelection& Selection) const;
	void ApplySelection(const FPDClothingSelection& Selection);

	/** 설정한 부위 목록이다. 반환 순서는 정해져 있지 않다. */
	UFUNCTION(BlueprintPure, Category = "PD|Clothing")
	TArray<FName> GetClothingParts() const;

	/** 이 부위의 실제 메시다. Get Material Slot Names로 사용할 슬롯 이름을 조회할 수 있다. */
	UFUNCTION(BlueprintPure, Category = "PD|Clothing")
	USkeletalMeshComponent* GetClothingMesh(FName Part) const;

	/** 이름으로 지정한 슬롯에 재질을 적용한다. 부위·슬롯·재질이 유효하지 않으면 false다. */
	UFUNCTION(BlueprintCallable, Category = "PD|Clothing")
	bool SetClothingMaterial(FName Part, FName MaterialSlot, UMaterialInterface* Material);

	/** 이 API로 처음 바꾸기 직전의 재질로 되돌린다. 변경 기록이 없으면 false다. */
	UFUNCTION(BlueprintCallable, Category = "PD|Clothing")
	bool ResetClothingMaterial(FName Part, FName MaterialSlot);

	/** 이 API가 교체한 슬롯을 모두 되돌린다. 런타임에 다른 메시로 교체된 부위는 건너뛴다. */
	UFUNCTION(BlueprintCallable, Category = "PD|Clothing")
	void ResetAllClothingMaterials();

private:
	int32 FindOriginalMaterialIndex(const USkeletalMeshComponent& Mesh, int32 MaterialIndex) const;

	UPROPERTY(Transient)
	TArray<FPDClothingOriginalMaterial> OriginalMaterials;
};
