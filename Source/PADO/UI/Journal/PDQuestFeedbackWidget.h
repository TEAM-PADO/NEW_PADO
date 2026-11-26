#pragma once
#include "Blueprint/UserWidget.h"
#include "UI/Journal/PDJournalTypes.h"
#include "NPC/Service/Struct/PDServiceRequest.h"
#include "NPC/Service/Struct/PDServiceResult.h"
#include "PDQuestFeedbackWidget.generated.h"

class UPDJournalViewModel;
class UPDServiceRequestSubsystem;

USTRUCT()
struct FPDServiceToastView
{
	GENERATED_BODY()
	UPROPERTY() FText Title;
	UPROPERTY() FText Name;
	UPROPERTY() FText Quantity;
	UPROPERTY() TObjectPtr<class UTexture2D> Icon=nullptr;
};
/** Non-blocking quest toasts. Kept in the common HUD in both station and raid. */
UCLASS()
class PADO_API UPDQuestFeedbackWidget : public UUserWidget
{
	GENERATED_BODY()
public:
	UPDQuestFeedbackWidget(const FObjectInitializer& Initializer);
	void ServiceCompleted(const FPDServiceRequest& Request,const FPDServiceResult& Result);
	/** Dismiss only the acceptance notice; never captures focus or changes quest state. */
	bool DismissAcceptedNotice();
protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual void NativeTick(const FGeometry&,float Delta) override;
private:
	friend class FPDJournalAppearanceTest;
	void ShowNextServiceToast();
	UPROPERTY(Transient) TObjectPtr<UPDServiceRequestSubsystem> ServiceRequests;
	UPROPERTY(Transient) TArray<FPDServiceToastView> ServiceQueue;
	TSet<int64> PresentedServiceRequests;
	FDelegateHandle ServiceHandle;
	float ServiceAge=MAX_flt;
	void Feedback(const FPDQuestFeedback& Event);
	void PaintToast(const TCHAR* Name,float Age,float Duration);
	struct FToastAppearance
	{
		FVector2D Translation;
		float Opacity;
	};
	TMap<TWeakObjectPtr<UWidget>, FToastAppearance> AuthoredToastAppearance;
	UPROPERTY(Transient) TObjectPtr<UPDJournalViewModel> Model;
	UPROPERTY() TSubclassOf<UUserWidget> LayoutClass;
	FDelegateHandle FeedbackHandle;
	float RefreshRemaining=0;
	float AcceptedAge=MAX_flt;
	UPROPERTY(Transient) bool bShowingQuestCompletion=false;
	float ProgressAge=MAX_flt;
	FPDQuestFeedback CurrentProgress;
	TArray<FPDQuestFeedback> ProgressQueue;
};
