#pragma once

#include "CoreMinimal.h"
#include "EditorValidatorBase.h"
#include "PDLevelValidator.generated.h"

class UPDGameFlowSettings;
class UWorld;

/** @brief 등록된 메뉴·캠프·제공 지역의 레벨 구성을 읽기 전용으로 검사합니다. */
UCLASS()
class PADOEDITOR_API UPDLevelValidator : public UEditorValidatorBase
{
	GENERATED_BODY()

public:
	/** @brief 게임·PIE 월드와 미등록·미제공 맵을 검사 대상에서 제외합니다. */
	static bool IsConfiguredWorld(const UWorld& World, const UPDGameFlowSettings& Settings);
	/** @brief 기존 설정·배포 검사와 레벨 검사를 조율하며 다른 맵을 로드하거나 저장하지 않습니다. */
	static EDataValidationResult ValidateConfiguredWorld(const UWorld& World, const UPDGameFlowSettings& Settings, FDataValidationContext& Context);
	/** @brief 로드된 액터만 검사합니다. 지역별 추가 조건은 별도 기본 엔진 검증기로 확장합니다. */
	static EDataValidationResult ValidateWorldLayout(const UWorld& World, const UPDGameFlowSettings& Settings, FDataValidationContext& Context);

protected:
	virtual bool CanValidateAsset_Implementation(const FAssetData& AssetData, UObject* Object, FDataValidationContext& Context) const override;
	virtual EDataValidationResult ValidateLoadedAsset_Implementation(const FAssetData& AssetData, UObject* Asset, FDataValidationContext& Context) override;
};
