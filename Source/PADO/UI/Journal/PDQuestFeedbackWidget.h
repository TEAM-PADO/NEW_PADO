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
protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual void NativeTick(const FGeometry&,float Delta) override;
private:
	void ShowNextServiceToast();
	UPROPERTY(Transient) TObjectPtr<UPDServiceRequestSubsystem> ServiceRequests;
	UPROPERTY(Transient) TArray<FPDServiceToastView> ServiceQueue;
	TSet<int64> PresentedServiceRequests;
	FDelegateHandle ServiceHandle;
	float ServiceAge=100.f;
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
