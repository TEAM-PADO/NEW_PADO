#include "UI/Raid/PDRaidEndWidget.h"

#include "Algo/Count.h"
#include "CommonTextBlock.h"
#include "Components/UniformGridPanel.h"
#include "Core/GameFlow/PDGameFlowSettings.h"
#include "Core/Raid/PDRaidGameState.h"
#include "Core/Raid/PDRaidResultSubsystem.h"
#include "Engine/LocalPlayer.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "UI/Common/PDButtonBase.h"
#include "UI/PDUISubsystem.h"
#include "UI/Raid/PDRaidResultItems.h"

#define LOCTEXT_NAMESPACE "PDRaidEnd"

void UPDRaidEndWidget::Setup(EPDRaidEndScreen InScreen, FGuid InRaidId, bool bInExtracted)
{
	Screen = InScreen;
	RaidId = InRaidId;
	bExtracted = bInExtracted;
	bConfirmed = false;
	bWaitingForFinisher = false;
	ReturnedColumns = MaxReturnedColumns;
	LastViewedPlayer.Reset();
	bIsModal = Screen != EPDRaidEndScreen::Spectator;
	bIsBackHandler = bIsModal;
	InputMode = bIsModal ? EPDUIInputMode::Menu : EPDUIInputMode::Game;
}

void UPDRaidEndWidget::NativeOnActivated()
{
	Super::NativeOnActivated();
	if (ActionButton)
	{
		ActionButton->OnClicked().AddUObject(this, &ThisClass::HandleAction);
		if (Screen == EPDRaidEndScreen::Outcome)
		{
			ActionButton->SetButtonText(LOCTEXT("Spectate", "파티원 관전"));
		}
	}
	if (OutcomeText)
	{
		OutcomeText->SetText(bExtracted ? LOCTEXT("Extracted", "탈출 성공") : LOCTEXT("Failed", "사망"));
		OutcomeText->SetColorAndOpacity(bExtracted ? SuccessColor : FailureColor);
	}
	if (Screen != EPDRaidEndScreen::Spectator)
	{
		FPDRaidResultPresentation Result;
		if (UGameInstance* Instance = GetGameInstance())
		{
			Results = Instance->GetSubsystem<UPDRaidResultSubsystem>();
			if (UPDRaidResultSubsystem* Source = Results.Get())
			{
				Source->OnRaidResultChanged.AddUniqueDynamic(this, &ThisClass::HandleResultChanged);
				if (Screen == EPDRaidEndScreen::Outcome) Source->GetOutcomeResult(RaidId, Result);
				else Source->GetLatestResult(Result);
			}
		}
		RefreshResult(Result.RaidId == RaidId ? Result : FPDRaidResultPresentation{});
	}
	RefreshParty();
}

void UPDRaidEndWidget::NativeOnDeactivated()
{
	if (ActionButton) ActionButton->OnClicked().RemoveAll(this);
	if (UPDRaidResultSubsystem* Source = Results.Get())
	{
		Source->OnRaidResultChanged.RemoveDynamic(this, &ThisClass::HandleResultChanged);
	}
	Results.Reset();
	Super::NativeOnDeactivated();
}

void UPDRaidEndWidget::HandleResultChanged(const FPDRaidResultPresentation& Result)
{
	if (Result.RaidId == RaidId) RefreshResult(Result);
}

void UPDRaidEndWidget::RefreshResult(const FPDRaidResultPresentation& Result)
{
	const bool bReady = Result.RaidId.IsValid();
	const FPDRegionDefinition* Region = GetDefault<UPDGameFlowSettings>()->FindRegion(Result.RegionId);
	const FText Dash = LOCTEXT("Unknown", "—");
	const int32 Seconds = FMath::Max(0, FMath::FloorToInt(Result.SurvivalSeconds));
	if (RegionText)
	{
		RegionText->SetText(Region ? Region->DisplayName : Result.RegionId.IsNone()
			? LOCTEXT("Raid", "레이드") : FText::FromName(Result.RegionId));
	}
	if (StatsText)
	{
		StatsText->SetText(FText::Format(LOCTEXT("Stats", "생존 {0}    ·    AI 처치 {1}"),
			bReady ? FText::FromString(FString::Printf(TEXT("%02d:%02d"), Seconds / 60, Seconds % 60)) : Dash,
			Result.bHasKillCount ? FText::AsNumber(Result.KillCount) : Dash));
	}
	if (CargoText)
	{
		const FText Count = bReady ? FText::AsNumber(Result.ReturnedItemCount) : Dash;
		CargoText->SetText(bExtracted ? FText::Format(LOCTEXT("Cargo", "가져온 물품 {0}"), Count)
			: FText::Format(LOCTEXT("Loss", "보존한 물품 {0}    ·    잃은 물품 {1}"),
				Count, bReady ? FText::AsNumber(Result.LostItemCount) : Dash));
	}
	if (ReturnedGrid) PDRaidResultItems::Populate(*this, *ReturnedGrid, ReturnedItemPrototype, Result.ReturnedItems, ReturnedColumns);
}

void UPDRaidEndWidget::RefreshParty()
{
	if (Screen == EPDRaidEndScreen::Debrief) RefreshDebriefAction();
	const APDRaidGameState* State = GetWorld() ? GetWorld()->GetGameState<APDRaidGameState>() : nullptr;
	if (!State) return;
	const TArray<FPDRaidParticipant>& Participants = State->GetRaidParticipants();
	if (Screen == EPDRaidEndScreen::Spectator)
	{
		bWaitingForFinisher = !Participants.ContainsByPredicate([](const FPDRaidParticipant& Row) { return Row.IsUnresolved(); });
		RefreshSpectator();
		return;
	}
	if (!PartyText) return;
	if (Screen == EPDRaidEndScreen::Outcome)
	{
		int32 Active = 0;
		for (const FPDRaidParticipant& Row : Participants) Active += Row.IsUnresolved() && !Row.bLeaving ? 1 : 0;
		PartyText->SetText(FText::Format(LOCTEXT("Remaining", "파티원 {0}명 레이드 진행 중"), FText::AsNumber(Active)));
		return;
	}
	TArray<FString> Rows;
	const APlayerController* Controller = GetOwningPlayer();
	for (const FPDRaidParticipant& Entry : Participants)
	{
		if (!IsValid(Entry.PlayerState)) continue;
		const bool bSelf = Controller && Controller->PlayerState == Entry.PlayerState;
		const FText Name = bSelf ? LOCTEXT("Self", "나") : FText::FromString(Entry.PlayerState->GetPlayerName());
		const FText Status = Entry.State == EPDRaidParticipantState::Extracted ? LOCTEXT("MemberExtracted", "탈출")
			: Entry.bLeaving ? LOCTEXT("MemberLeft", "이탈") : LOCTEXT("MemberFailed", "사망");
		FString Row = FText::Format(LOCTEXT("PartyRow", "{0}    ·    {1}"), Name, Status).ToString();
		if (bSelf) Rows.Insert(MoveTemp(Row), 0);
		else Rows.Add(MoveTemp(Row));
	}
	PartyText->SetText(FText::FromString(FString::Join(Rows, TEXT("\n"))));
}

const APlayerState* UPDRaidEndWidget::GetViewedPlayer() const
{
	const APlayerController* Controller = GetOwningPlayer();
	const APawn* ViewedPawn = Controller ? Cast<APawn>(Controller->GetViewTarget()) : nullptr;
	const APlayerState* Viewed = ViewedPawn ? ViewedPawn->GetPlayerState() : nullptr;
	return Viewed && Viewed != Controller->PlayerState ? Viewed : nullptr;
}

void UPDRaidEndWidget::RefreshSpectator()
{
	const APDRaidGameState* State = GetWorld() ? GetWorld()->GetGameState<APDRaidGameState>() : nullptr;
	const APlayerState* Viewed = bWaitingForFinisher && State ? State->GetRaidDebriefGate().Finisher.Get() : GetViewedPlayer();
	LastViewedPlayer = Viewed;
	FText Label = Viewed ? FText::FromString(Viewed->GetPlayerName()) : FText::GetEmpty();
	if (bWaitingForFinisher && Viewed && State)
	{
		if (const FPDRaidParticipant* Participant = State->FindRaidParticipant(Viewed))
		{
			Label = FText::Format(LOCTEXT("FinishTarget", "{0} · {1}"), Label,
				Participant->State == EPDRaidParticipantState::Extracted ? LOCTEXT("MemberExtracted", "탈출") : LOCTEXT("MemberFailed", "사망"));
		}
	}
	if (SpectatorName) SpectatorName->SetText(Label);
	if (!SpectatorStatus) return;
	SpectatorStatus->SetText(bWaitingForFinisher ? LOCTEXT("FinisherPending", "마지막 대원의 결과 확인 대기")
		: Viewed ? LOCTEXT("InRaid", "레이드 진행 중") : LOCTEXT("Searching", "관전 대상 전환 중"));
}

void UPDRaidEndWidget::NativeTick(const FGeometry& Geometry, float DeltaSeconds)
{
	Super::NativeTick(Geometry, DeltaSeconds);
	if (Screen == EPDRaidEndScreen::Spectator && !bWaitingForFinisher && GetViewedPlayer() != LastViewedPlayer.Get())
	{
		RefreshSpectator();
	}
	if (ReturnedGrid)
	{
		const float Width = ReturnedGrid->GetCachedGeometry().GetLocalSize().X;
		const int32 Columns = PDRaidResultItems::FitColumns(Width, ReturnedCellPitch, MaxReturnedColumns);
		if (Width > 0.f && Columns != ReturnedColumns)
		{
			ReturnedColumns = Columns;
			FPDRaidResultPresentation Result;
			if (UPDRaidResultSubsystem* Source = Results.Get(); Source && Source->GetLatestResult(Result) && Result.RaidId == RaidId)
			{
				PDRaidResultItems::Populate(*this, *ReturnedGrid, ReturnedItemPrototype, Result.ReturnedItems, ReturnedColumns);
			}
		}
	}
}

UWidget* UPDRaidEndWidget::NativeGetDesiredFocusTarget() const
{
	return ActionButton;
}

void UPDRaidEndWidget::RefreshDebriefAction()
{
	if (!ActionButton) return;
	const APDRaidGameState* State = GetWorld() ? GetWorld()->GetGameState<APDRaidGameState>() : nullptr;
	const bool bHasParty = State && Algo::CountIf(State->GetRaidParticipants(), [](const FPDRaidParticipant& Entry)
	{
		return IsValid(Entry.PlayerState) && !Entry.bLeaving;
	}) > 1;
	ActionButton->SetIsEnabled(!bConfirmed);
	const FText Solo = bConfirmed ? LOCTEXT("Returning", "정거장으로 복귀 중") : LOCTEXT("ReturnToStation", "정거장으로 복귀");
	const FText Party = bConfirmed ? LOCTEXT("WaitingForParty", "파티원 대기 중") : LOCTEXT("ReadyToReturn", "복귀 준비 완료");
	ActionButton->SetButtonText(bHasParty ? Party : Solo);
}

void UPDRaidEndWidget::HandleAction()
{
	UPDUISubsystem* UI = GetOwningLocalPlayer() ? GetOwningLocalPlayer()->GetSubsystem<UPDUISubsystem>() : nullptr;
	if (!UI || bConfirmed) return;
	if (Screen == EPDRaidEndScreen::Outcome)
	{
		UI->StartRaidSpectating();
	}
	else if (Screen == EPDRaidEndScreen::Debrief)
	{
		bConfirmed = true;
		RefreshDebriefAction();
		UI->AcknowledgeRaidResult();
	}
}

#undef LOCTEXT_NAMESPACE
