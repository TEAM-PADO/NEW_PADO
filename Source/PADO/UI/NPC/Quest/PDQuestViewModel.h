#pragma once
#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "UI/ViewModel/PDViewModelBase.h"
#include "UI/NPC/Quest/PDQuestSnapshot.h"
#include "UI/NPC/Quest/PDQuestRequest.h"
#include "PDQuestViewModel.generated.h"

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FPDQuestRequestDelegate, const FPDQuestRequest&, Request);
DECLARE_MULTICAST_DELEGATE_OneParam(FPDQuestNativeRequest, const FPDQuestRequest&);

UCLASS(Blueprintable)
class PADO_API UPDQuestViewModel : public UPDViewModelBase
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintReadOnly) FPDQuestSnapshot Snapshot;
	UPROPERTY(BlueprintReadOnly) bool bKnown = false;
	UPROPERTY(BlueprintReadOnly) bool bBusy = false;
	UPROPERTY(BlueprintReadOnly) FText StatusText;
	UPROPERTY(BlueprintReadOnly, FieldNotify) int32 PresentationRevision = 0;
	UPROPERTY(BlueprintAssignable) FPDQuestRequestDelegate OnRequest;
	FPDQuestNativeRequest OnNativeRequest;
	UFUNCTION(BlueprintCallable) bool SetSnapshot(const FPDQuestSnapshot& Value);
	UFUNCTION(BlueprintPure) bool CanRequest() const;
	UFUNCTION(BlueprintCallable) bool RequestAction();
	UFUNCTION(BlueprintCallable) bool CompleteRequest(FGuid Id, bool bSuccess, FText Message, const FPDQuestSnapshot& Value);
	UFUNCTION(BlueprintCallable) void ClearContext();
	static FText Text(const TCHAR* Key);
	static bool IsValidSnapshot(const FPDQuestSnapshot& Value);
protected:
	virtual void OnViewModelDeinitialized() override;
	virtual void OnPlayerControllerChanged(APlayerController*) override;
private:
	FGuid PendingId;
	FTSTicker::FDelegateHandle Timeout;
	void Notify();
	void StopTimeout();
};
