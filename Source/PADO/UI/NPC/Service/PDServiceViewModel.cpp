// Copyright PADO. All Rights Reserved.

#include "UI/NPC/Service/PDServiceViewModel.h"
#include "UI/Journal/PDQuestPresentation.h"
#include "NPC/Service/PDQuestEvaluation.h"

#include "Engine/LocalPlayer.h"
#include "PADO/Item/Catalog/PDItemCatalog.h"
#include "PADO/Item/Catalog/PDItemCatalogSubsystem.h"
#include "PADO/Item/Definition/PDItemDefinition.h"
#include "UI/NPC/Service/PDServiceRequestSubsystem.h"
#include "UI/PDUISubsystem.h"
#include "UI/Save/ViewModel/PDSaveStatusViewModel.h"
#include "Core/Profile/PDProfileSubsystem.h"
#include "Engine/GameInstance.h"

namespace PDServiceText
{
	const TCHAR* const TableId = TEXT("/Game/PADO/UI/Localization/ST_Service.ST_Service");

	FText ItemName(const FGameplayTag& ItemId, const UObject* WorldContext)
	{
		const UPDItemCatalog* Catalog = WorldContext ? UPDItemCatalogSubsystem::GetCatalog(WorldContext) : nullptr;
		const UPDItemDefinition* Definition = Catalog ? Catalog->FindDefinition(ItemId) : nullptr;
		return Definition && !Definition->DisplayName.IsEmpty() ? Definition->DisplayName : FText::FromName(ItemId.GetTagName());
	}

	/** 지급물 없이 끝난 요청이 무엇을 했는지 알린다. 의뢰 수락을 "완료"로 읽지 않게 한다. */
	FText DoneText(const EPDServiceType Service)
	{
		switch (Service)
		{
		case EPDServiceType::QuestAccept: return UPDServiceViewModel::Text(TEXT("Done.QuestAccept"));
		case EPDServiceType::ResearchUpgrade: return UPDServiceViewModel::Text(TEXT("Done.Research"));
		default: return UPDServiceViewModel::Text(TEXT("Status.Done"));
		}
	}

	FText SaveText(const EPDServiceSaveState State)
	{
		switch (State)
		{
		case EPDServiceSaveState::Pending: return UPDServiceViewModel::Text(TEXT("Save.Pending"));
		case EPDServiceSaveState::Saved: return UPDServiceViewModel::Text(TEXT("Save.Saved"));
		case EPDServiceSaveState::Failed: return UPDServiceViewModel::Text(TEXT("Save.Failed"));
		case EPDServiceSaveState::Retrying: return UPDServiceViewModel::Text(TEXT("Save.Retrying"));
		default: return FText::GetEmpty();
		}
	}
}

FText UPDServiceViewModel::Text(const TCHAR* Key)
{
	return FText::FromStringTable(PDServiceText::TableId, Key, EStringTableLoadingPolicy::FindOrFullyLoad);
}

FText UPDServiceViewModel::DescribeSave(const EPDServiceFileSaveState State)
{
	switch (State)
	{
	case EPDServiceFileSaveState::Pending: return Text(TEXT("Save.Pending"));
	case EPDServiceFileSaveState::Saved: return Text(TEXT("Save.Saved"));
	case EPDServiceFileSaveState::Failed: return Text(TEXT("Save.Failed"));
	default: return Text(TEXT("Save.NotScheduled"));
	}
}

FText UPDServiceViewModel::DescribeResult(const FPDServiceResult& Result, const UObject* WorldContext)
{
	if(Result.Service==EPDServiceType::QuestSubmit && Result.QuestBlockReason!=EPDQuestBlockReason::None)
	{
		FPDQuestEvaluation Evaluation;Evaluation.Reason=Result.QuestBlockReason;
		return PDQuestPresentation::SubmissionReason(Evaluation);
	}
	switch (Result.Code)
	{
	case EPDServiceResultCode::Pending:
		return Text(TEXT("Status.Pending"));
	case EPDServiceResultCode::Duplicate:
		return FText::GetEmpty();
	case EPDServiceResultCode::Busy:
		return Text(TEXT("Client.Busy"));
	case EPDServiceResultCode::NoConnection:
		return Text(TEXT("Client.NoConnection"));
	case EPDServiceResultCode::TimedOut:
		return Text(TEXT("Client.TimedOut"));
	case EPDServiceResultCode::Success:
	{
		// 얻은 것이 들어간 곳, 그리고 저장 상태(저장 확인 전에는 "저장 완료"로 보이지 않는다).
		const FText Done = Result.DeliveredTo == EPDServiceDelivery::Inventory ? Text(TEXT("Delivered.Inventory"))
			: Result.DeliveredTo == EPDServiceDelivery::Stash ? Text(TEXT("Delivered.Stash")) : PDServiceText::DoneText(Result.Service);
		const FText Save = PDServiceText::SaveText(Result.SaveState);
		return Save.IsEmpty() ? Done : FText::Format(Text(TEXT("Status.WithSave")), Done, Save);
	}
	default:
	{
		// 서버 거절: 사유 문구(사유 코드 이름이 키), 부족분, 그리고 아무것도 바뀌지 않았다는 안내.
		const FString Key = TEXT("Reject.") + StaticEnum<EPDServiceResultCode>()->GetNameStringByValue(static_cast<int64>(Result.Code));
		FText Reason = Text(*Key);
		if (!Result.Missing.IsEmpty())
		{
			TArray<FText> Parts;
			for (const FPDServiceMissing& Missing : Result.Missing)
			{
				Parts.Add(FText::Format(Text(TEXT("Missing.Format")), PDServiceText::ItemName(Missing.ItemId, WorldContext), FText::AsNumber(Missing.Count)));
			}
			Reason = FText::Format(Text(TEXT("Status.WithDetail")), Reason, FText::Join(Text(TEXT("Missing.Separator")), Parts));
		}
		return FText::Format(Text(TEXT("Reject.Format")), Reason);
	}
	}
}

UPDServiceRequestSubsystem* UPDServiceViewModel::GetRequests() const
{
	const ULocalPlayer* Player = GetOwningLocalPlayer();
	return Player ? Player->GetSubsystem<UPDServiceRequestSubsystem>() : nullptr;
}

void UPDServiceViewModel::OnViewModelInitialized()
{
	if (UPDServiceRequestSubsystem* Requests = GetRequests())
	{
		Requests->OnServiceRequestComplete.AddUniqueDynamic(this, &ThisClass::HandleRequestComplete);
		SaveStateHandle = Requests->OnSaveStateChanged.AddUObject(this, &ThisClass::HandleSaveStateChanged);
		Requests->RefreshProfileSaveStates();
	}
	ApplySave();
}

void UPDServiceViewModel::OnViewModelDeinitialized()
{
	if (UPDServiceRequestSubsystem* Requests = GetRequests())
	{
		Requests->OnServiceRequestComplete.RemoveDynamic(this, &ThisClass::HandleRequestComplete);
		Requests->OnSaveStateChanged.Remove(SaveStateHandle);
	}
	SaveStateHandle.Reset();
}

void UPDServiceViewModel::OnPlayerControllerChanged(APlayerController* NewPlayerController)
{
	ClearStatus();
}

FPDServiceResult UPDServiceViewModel::Request(const FPDServiceRequest& InRequest)
{
	UPDServiceRequestSubsystem* Requests = GetRequests();
	FPDServiceResult Result;
	if (Requests)
	{
		Result = Requests->RequestService(InRequest);
	}
	else
	{
		Result.Service = InRequest.Service;
		Result.Code = EPDServiceResultCode::NoConnection;
	}
	Apply(Result);
	return Result;
}

FPDServiceResult UPDServiceViewModel::Retry()
{
	UPDServiceRequestSubsystem* Requests = GetRequests();
	FPDServiceResult Result;
	Result.Code = EPDServiceResultCode::InvalidRequest;
	if (Requests && Requests->CanRetry())
	{
		Result = Requests->RetryLastRequest();
		Apply(Result);
	}
	return Result;
}

void UPDServiceViewModel::ClearStatus()
{
	UPDServiceRequestSubsystem* Requests = GetRequests();
	if (Requests) Requests->RefreshProfileSaveStates();
	if (Requests && Requests->IsBusy())
	{
		return;
	}
	LastResult = FPDServiceResult();
	StatusText = FText::GetEmpty();
	bBusy = false;
	bCanRetry = Requests && Requests->CanRetry();
	Notify();
}

bool UPDServiceViewModel::RetrySave()
{
	if (!bCanRetrySave)
	{
		return false;
	}
	const ULocalPlayer* Player = GetOwningLocalPlayer();
	UPDUISubsystem* UI = Player ? Player->GetSubsystem<UPDUISubsystem>() : nullptr;
	UPDSaveStatusViewModel* Save = UI ? UI->FindOrCreateViewModel<UPDSaveStatusViewModel>() : nullptr;
	if (!Save || !Save->RequestRetrySave())
	{
		return false;
	}
	bSaveRetryRequested = true;
	ApplySave();
	Notify();
	return true;
}

void UPDServiceViewModel::HandleRequestComplete(const FPDServiceResult& Result)
{
	Apply(Result);
}

void UPDServiceViewModel::HandleSaveStateChanged()
{
	// 새 저장 상태가 왔다(재시도의 새 시도 포함). 다시 저장하는 중 표시는 이 상태로 바뀐다.
	bSaveRetryRequested = false;
	ApplySave();
	Notify();
}

void UPDServiceViewModel::ApplySave()
{
	const UPDServiceRequestSubsystem* Requests = GetRequests();
	if (!Requests || !Requests->HasSaveState())
	{
		SaveText = FText::GetEmpty();
		bCanRetrySave = false;
		return;
	}
	const EPDServiceFileSaveState State = Requests->GetLatestSave().State;
	const ULocalPlayer* Player = GetOwningLocalPlayer();
	const UGameInstance* Instance = Player ? Player->GetGameInstance() : nullptr;
	const UPDProfileSubsystem* Profile = Instance ? Instance->GetSubsystem<UPDProfileSubsystem>() : nullptr;
	const bool bRetrying = State == EPDServiceFileSaveState::Failed
		&& (bSaveRetryRequested || (Profile && Profile->IsSaveRetryPending()));
	SaveText = FText::Format(Text(TEXT("Save.Line")), bRetrying ? Text(TEXT("Save.Retrying")) : DescribeSave(State));
	bCanRetrySave = State == EPDServiceFileSaveState::Failed && !bRetrying;
}

void UPDServiceViewModel::Apply(const FPDServiceResult& Result)
{
	const UPDServiceRequestSubsystem* Requests = GetRequests();
	bBusy = Requests && Requests->IsBusy();
	bCanRetry = Requests && Requests->CanRetry();
	if (Result.Code == EPDServiceResultCode::Busy && bBusy)
	{
		// 기다리는 요청의 표시("처리 중")를 그대로 둔다.
	}
	else if (Result.Code != EPDServiceResultCode::Duplicate)
	{
		LastResult = Result;
		StatusText = DescribeResult(Result, GetOwningLocalPlayer());
	}
	else if (LastResult.Code == EPDServiceResultCode::Pending || LastResult.Code == EPDServiceResultCode::TimedOut)
	{
		// 다시 보낸 요청이 이미 처리된 경우다. 결과는 진행 상태 갱신으로 보이므로 처리 완료만 알린다.
		LastResult = Result;
		StatusText = Text(TEXT("Status.Done"));
	}
	Notify();
}

void UPDServiceViewModel::Notify()
{
	UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(StatusText);
	UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(bBusy);
	UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(bCanRetry);
	UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(SaveText);
	UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(bCanRetrySave);
	UE_MVVM_SET_PROPERTY_VALUE(PresentationRevision, PresentationRevision == MAX_int32 ? 0 : PresentationRevision + 1);
}
