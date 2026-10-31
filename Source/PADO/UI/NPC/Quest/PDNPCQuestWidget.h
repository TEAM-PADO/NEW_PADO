#pragma once
#include "CoreMinimal.h"
#include "UI/Common/PDUserWidget.h"
#include "PDNPCQuestWidget.generated.h"

class UPDQuestViewModel;
class UPDButtonBase;
class UVerticalBox;
class UCommonTextBlock;
class UStringTable;

UCLASS(Blueprintable)
class PADO_API UPDNPCQuestWidget : public UPDUserWidget
{
	GENERATED_BODY()
public:
	UPDNPCQuestWidget(const FObjectInitializer& Initializer);
	UPROPERTY(EditDefaultsOnly, Category = "PADO|NPC|Layout") TSubclassOf<UUserWidget> LayoutClass;
	UPROPERTY(EditDefaultsOnly) TObjectPtr<UStringTable> QuestTextTable;
	UPROPERTY(EditDefaultsOnly) TSubclassOf<UPDButtonBase> ButtonClass;
	UPROPERTY(BlueprintReadWrite) bool bTestMode = false;
	UPROPERTY(BlueprintReadOnly, Transient) TObjectPtr<UPDQuestViewModel> ViewModel;
	UFUNCTION(BlueprintCallable) void RefreshPresentation();
protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
private:
	TWeakObjectPtr<UPDButtonBase> BoundAction;
	UPROPERTY(Transient) TObjectPtr<UVerticalBox> Body;
	void HandleStateChanged(UObject*, UE::FieldNotification::FFieldId);
};
