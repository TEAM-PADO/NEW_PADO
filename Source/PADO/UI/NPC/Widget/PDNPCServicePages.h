#pragma once

#include "Components/EditableTextBox.h"
#include "GameplayTagContainer.h"
#include "UObject/Object.h"
#include "PDNPCServicePages.generated.h"

class UPDNPCTradeWidget;
class UPDServiceTradeBinding;
class UPDServiceViewModel;
class UPDButtonBase;
class UCommonTextBlock;
class UVerticalBox;
class UPanelWidget;
class UPDItemDefinition;
class UPDNPCServiceItemWidget;
struct FPDNPCMenuBookmark;
/** Behavior for the existing Blueprint layouts mounted in the service screen. */
UCLASS(Abstract)
class UPDNPCServicePage : public UObject
{
	GENERATED_BODY()

protected:
	UPDNPCTradeWidget& Screen() const;
	UPDServiceTradeBinding* GetServiceBinding() const;
	UPDServiceViewModel* GetServiceViewModel() const;
	UUserWidget* MountView(TSubclassOf<UUserWidget> Class);
	void AttachView();
	void NotifyPresentationChanged();
	UCommonTextBlock* AddText(UVerticalBox* Parent, FText Label, bool bMuted = false, bool bTitle = false, FName Variant = NAME_None);
	UPDButtonBase* AddListEntry(UVerticalBox* Parent, FText Label, FText Hint, TFunction<void()> Action, bool bLocked = false, bool bCompleted = false);
	UPDNPCServiceItemWidget* AddItemSlot(UPanelWidget* Parent, const UPDItemDefinition* Definition, FText Count,
		FText Status = FText::GetEmpty(), bool bMissing = false, bool bLocked = false);
	UUserWidget* AddMaterialRow(UPanelWidget* Parent, UUserWidget* Prototype, const UPDItemDefinition* Definition, FText Count, bool bMissing);

	UPROPERTY(Transient) TObjectPtr<UUserWidget> PageView;
};

UCLASS()
class UPDNPCQuestPage : public UPDNPCServicePage
{
	GENERATED_BODY()

public:
	void ResetSelection() { SelectedServiceQuest = NAME_None; CompletedPresentation = NAME_None; bSelectedQuestWasAccepted = false; }
	void Refresh();

private:
	FName SelectedServiceQuest;
	FName CompletedPresentation;
	bool bSelectedQuestWasAccepted = false;
	TWeakObjectPtr<UPDButtonBase> BoundQuestAction;
	TWeakObjectPtr<UPDButtonBase> BoundQuestBack;
};

UCLASS()
class UPDNPCResearchPage : public UPDNPCServicePage
{
	GENERATED_BODY()
public:
	void ResetSelection();
	void ClearConfirmation() { ConfirmResearch = NAME_None; }
	void Refresh();
	UWidget* GetFocusTarget() const { return ResearchFocusTarget; }
	void CaptureMenuBookmark(FPDNPCMenuBookmark& Bookmark) const;
	void RestoreMenuBookmark(const FPDNPCMenuBookmark& Bookmark);
private:
	FName SelectedResearch;
	int32 SelectedResearchStage = 0;
	bool bResearchFollowNext = true;
	UPROPERTY(Transient) TObjectPtr<UWidget> ResearchFocusTarget;
	int64 ResearchProgressRevision = -1;
	int64 ResearchInventoryRevision = -1;
	FName ConfirmResearch;
	TWeakObjectPtr<UPDButtonBase> BoundResearchPurchase;
	TWeakObjectPtr<UPDButtonBase> BoundResearchCancel;
	TMap<FName, int32> PresentedLevels;
};

UCLASS()
class UPDNPCCraftPage : public UPDNPCServicePage
{
	GENERATED_BODY()

public:
	void ResetSelection();
	void ClearDisplay();
	void Refresh();
	void CaptureMenuBookmark(FPDNPCMenuBookmark& Bookmark) const;
	void RestoreMenuBookmark(const FPDNPCMenuBookmark& Bookmark);

private:
	UFUNCTION() void HandleCraftQuantityCommitted(const FText& Text, ETextCommit::Type CommitMethod);
	FGameplayTag SelectedCraftItem;
	int32 CraftQuantity = 1;
	int32 CraftMaximum = 0;
	TWeakObjectPtr<class APDNPCItemDisplay> ItemDisplay;
};
