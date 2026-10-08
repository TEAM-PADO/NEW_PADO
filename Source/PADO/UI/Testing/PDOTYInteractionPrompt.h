#pragma once
#include "CoreMinimal.h"
#include "UI/Common/PDUserWidget.h"
#include "PDOTYInteractionPrompt.generated.h"
class UCommonTextBlock;
class UHorizontalBox;
/** Passive themed prompt; does not capture gameplay input. */
UCLASS()
class PADO_API UPDOTYInteractionPrompt : public UPDUserWidget
{
 GENERATED_BODY()
public:
 UPDOTYInteractionPrompt(const FObjectInitializer& Initializer);
 void SetPrompt(const FText& Action, bool bShow);
 void SetName(const FText& Name);
 bool IsPromptVisible() const;
protected:
 virtual TSharedRef<SWidget> RebuildWidget() override;
private:
 UPROPERTY(Transient) TObjectPtr<UCommonTextBlock> ActionText;
 UPROPERTY(Transient) TObjectPtr<UCommonTextBlock> NameText;
 UPROPERTY(Transient) TObjectPtr<UHorizontalBox> PromptRow;
};
