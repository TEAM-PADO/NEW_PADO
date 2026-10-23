#pragma once

#include "CoreMinimal.h"
#include "CommonButtonBase.h"
#include "Components/Widget.h"
#include "PDResearchStageButton.generated.h"

class UBorder;
class UImage;

/** Small runtime vector icons; no editor-only brushes or new texture assets. */
UCLASS()
class PADO_API UPDResearchIcon : public UWidget
{
	GENERATED_BODY()
public:
	int32 Kind = 0;
protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
};

/** Research-only square selector. Selecting a stage never purchases it. */
UCLASS()
class PADO_API UPDResearchStageButton : public UCommonButtonBase
{
	GENERATED_BODY()
public:
	void SetStageState(bool bCompleted, bool bInSelected, bool bNext);
protected:
	virtual void InitializeNativeClassData() override;
	virtual void NativePreConstruct() override;
	virtual void NativeOnHovered() override;
	virtual void NativeOnUnhovered() override;
private:
	void RefreshStage();
	bool bComplete = false;
	bool bHighlighted = false;
	bool bAvailable = false;
	UPROPERTY(Transient) TObjectPtr<UBorder> Outline;
	UPROPERTY(Transient) TObjectPtr<UBorder> Fill;
	UPROPERTY(Transient) TObjectPtr<UPDResearchIcon> Check;
};
