#pragma once
#include "UI/PDActivatableWidget.h"
#include "UI/Journal/PDJournalTypes.h"
#include "UI/NPC/Widget/PDNPCMenuBookmark.h"
#include "PDJournalWidget.generated.h"

class UPDJournalViewModel;
class UPDButtonBase;
class UPDNPCServiceItemWidget;
class UTexture2D;
class UPDNPCTradeWidget;

/** Shared record browser. Only the quest section is supplied today; records are section-keyed values. */
UCLASS()
class PADO_API UPDJournalWidget : public UPDActivatableWidget
{
	GENERATED_BODY()
public:
	UPDJournalWidget(const FObjectInitializer& Initializer);
	static TSubclassOf<UPDJournalWidget> GetPresentationClass();
	void SetReturnContext(FName NpcId,const FPDNPCMenuBookmark& Bookmark);
	void OpenRecord(FName Id);
	void PresentCompletion(const FPDJournalEntry& Entry,UPDNPCTradeWidget* Source);
protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativeConstruct() override;
	virtual void NativeTick(const FGeometry&,float Delta) override;
	virtual void NativeOnActivated() override;
	virtual void NativeDestruct() override;
	virtual void NativeOnDeactivated() override;
	virtual bool NativeOnHandleBackAction() override;
	virtual FReply NativeOnPreviewKeyDown(const FGeometry&,const FKeyEvent&) override;
	virtual UWidget* NativeGetDesiredFocusTarget() const override;
	/** The saved screen owns entrance timing and displacement. */
	UPROPERTY(EditDefaultsOnly, Category = "PADO|Journal|Motion", meta = (ClampMin = "0")) float EntranceSeconds = .18f;
	UPROPERTY(EditDefaultsOnly, Category = "PADO|Journal|Motion") FVector2D EntranceOffset = FVector2D(0,10);
private:
	void Refresh();
	void Select(FName Id);
	void SetFilter(bool bCompleted);
	void Overview();
	void Finish();
	void NavigateStation(bool bTraders);
	void FillItems(class UPanelWidget* Parent,const TArray<struct FPDServiceQuestItem>& Items,bool bUnlocks=false);
	void SetLabel(const TCHAR* Name,const FText& Text);
	UPROPERTY(Transient) TObjectPtr<UPDJournalViewModel> Model;
	UPROPERTY() TSubclassOf<UPDButtonBase> RecordCardClass;
	UPROPERTY() TSubclassOf<UPDButtonBase> RecordRowClass;
	UPROPERTY() TSubclassOf<UPDNPCServiceItemWidget> RewardClass;
	UPROPERTY() TObjectPtr<class UDataTable> QuestTableForCooking;
	UPROPERTY() TObjectPtr<class UDataTable> NPCTableForCooking;
	TArray<FPDJournalEntry> Entries;
	FPDJournalEntry Completion;
	FName SelectedId;
	FName ReturnNPC;
	FPDNPCMenuBookmark ReturnBookmark;
	TWeakObjectPtr<UPDNPCTradeWidget> CompletionSource;
	FDelegateHandle JournalHandle;
	bool bCompletedFilter=true;
	bool bDetail=false;
	bool bCompletion=false;
	bool bFinished=false;
	bool bStationNavigation=false;
	float TransitionAge=0;
	FVector2D AuthoredPagesTranslation;
	float AuthoredPagesOpacity=1.f;
	bool bCapturedPagesAppearance=false;
	UPROPERTY(Transient) FSlateBrush StoryArtworkFallback;
	bool bCapturedStoryArtwork=false;
};
