#pragma once

#include "Components/EditableTextBox.h"
#include "GameplayTagContainer.h"
#include "UObject/Object.h"
#include "PDNPCServicePages.generated.h"

class UPDNPCTradeWidget;
class UPDServiceTradeBinding;
class UPDServiceViewModel;
class UPDButtonBase;
class UCommonButtonBase;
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
	/** Keep authored entries alive; only rebuild panel slots when membership or order changes. */
	void BeginRows(std::initializer_list<UPanelWidget*> Panels);
	void RegisterRows(UPanelWidget* Panel);
	void EndRows();
	UUserWidget* UseRow(UPanelWidget* Parent, TSubclassOf<UUserWidget> Class, FName Key = NAME_None, bool* bCreated = nullptr);
	void BindRowAction(UCommonButtonBase& Button, TFunction<void()> Action);
	UCommonTextBlock* AddText(UVerticalBox* Parent, FText Label, bool bMuted = false, bool bTitle = false, FName Variant = NAME_None);
	UPDButtonBase* AddListEntry(UVerticalBox* Parent, FText Label, FText Hint, TFunction<void()> Action, bool bLocked = false, bool bCompleted = false);
	UPDNPCServiceItemWidget* AddItemSlot(UPanelWidget* Parent, const UPDItemDefinition* Definition, FText Count,
		FText Status = FText::GetEmpty(), bool bMissing = false, bool bLocked = false);
	UUserWidget* AddMaterialRow(UPanelWidget* Parent, UUserWidget* Prototype, const UPDItemDefinition* Definition, FText Count, bool bMissing);

	UPROPERTY(Transient) TObjectPtr<UUserWidget> PageView;

private:
	UPROPERTY(Transient) TMap<FName, TObjectPtr<UUserWidget>> CachedRows;
	TMap<UPanelWidget*, TArray<UUserWidget*>> DesiredRows;
	TMap<TWeakObjectPtr<UCommonButtonBase>, TFunction<void()>> RowActions;
};

UCLASS()
class UPDNPCQuestPage : public UPDNPCServicePage
{
	GENERATED_BODY()

public:
	void AcknowledgeCompletion();
	void CaptureMenuBookmark(FPDNPCMenuBookmark& Bookmark) const;
	void RestoreMenuBookmark(const FPDNPCMenuBookmark& Bookmark);
	void ShowCompletedQuest(FName Id) { SelectQuest(Id); }
	void ResetSelection() { SelectedServiceQuest = NAME_None; CompletedPresentation = NAME_None; bSelectedQuestWasAccepted = false; QuestFilter = INDEX_NONE; }
	void Refresh();

private:
	void SelectQuest(FName Id);
	FName SelectedServiceQuest;
	FName CompletedPresentation;
	bool bSelectedQuestWasAccepted = false;
	int32 QuestFilter = INDEX_NONE;
	TWeakObjectPtr<UUserWidget> BoundFilterView;
	TWeakObjectPtr<UPDButtonBase> BoundQuestBack;
	TWeakObjectPtr<class UImage> AuthoredQuestImage;
	UPROPERTY(Transient) FSlateBrush QuestArtworkFallback;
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
	void Refresh();
	void UpdateRecipeGridSize();
	void CaptureMenuBookmark(FPDNPCMenuBookmark& Bookmark) const;
	void RestoreMenuBookmark(const FPDNPCMenuBookmark& Bookmark);

private:
	UFUNCTION() void HandleCraftQuantityCommitted(const FText& Text, ETextCommit::Type CommitMethod);
	FGameplayTag SelectedCraftItem;
	int32 CraftQuantity = 1;
	int32 CraftMaximum = 0;
};
