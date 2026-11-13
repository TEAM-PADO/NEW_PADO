#pragma once
#include "Blueprint/UserWidget.h"
#include "UI/Journal/PDJournalTypes.h"
#include "PDQuestFeedbackWidget.generated.h"

class UPDJournalViewModel;
/** Non-blocking quest toasts. Kept in the common HUD in both station and raid. */
UCLASS()
class PADO_API UPDQuestFeedbackWidget : public UUserWidget
{
	GENERATED_BODY()
public:
	UPDQuestFeedbackWidget(const FObjectInitializer& Initializer);
protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual void NativeTick(const FGeometry&,float Delta) override;
private:
	void Feedback(const FPDQuestFeedback& Event);
	void PaintToast(const TCHAR* Name,float Age,float Duration);
	UPROPERTY(Transient) TObjectPtr<UPDJournalViewModel> Model;
	UPROPERTY() TSubclassOf<UUserWidget> LayoutClass;
	FDelegateHandle FeedbackHandle;
	float RefreshRemaining=0;
	float AcceptedAge=100;
	float ProgressAge=100;
	FPDQuestFeedback CurrentProgress;
	TArray<FPDQuestFeedback> ProgressQueue;
};
