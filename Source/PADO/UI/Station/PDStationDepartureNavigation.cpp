#include "UI/PDUISubsystem.h"
#include "Character/PDPlayerController.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "TimerManager.h"
#include "Templates/Function.h"
#include "UI/PDPrimaryLayoutWidget.h"
#include "UI/PDUILog.h"
#include "UI/Inventory/PDInventoryScreenWidget.h"
#include "UI/Station/PDStationPrepWidget.h"
#include "UI/Station/ViewModel/PDStationViewModel.h"
#include "Widgets/CommonActivatableWidgetContainer.h"

namespace
{
	// CommonUI retains the closing widget as active during its transition. Wait for
	// the displayed-widget change instead of racing that transition on the next tick.
	void AfterDepartureLayerCloses(UPDUISubsystem& Owner, UCommonActivatableWidgetContainerBase* Layer,
		UCommonActivatableWidget* Closing, TFunction<void()> Next)
	{
		const TWeakObjectPtr<UPDUISubsystem> WeakOwner(&Owner);
		const auto Schedule = [WeakOwner, Next]
		{
			if (auto* UI = WeakOwner.Get(); UI && UI->GetWorld())
				UI->GetWorld()->GetTimerManager().SetTimerForNextTick(FTimerDelegate::CreateWeakLambda(UI, [Next] { Next(); }));
		};
		if (!Layer || Layer->GetActiveWidget() != Closing) { Schedule(); return; }
		const TWeakObjectPtr<UCommonActivatableWidgetContainerBase> WeakLayer(Layer);
		const TWeakObjectPtr<UCommonActivatableWidget> WeakClosing(Closing);
		const TSharedRef<FDelegateHandle> Handle = MakeShared<FDelegateHandle>();
		*Handle = Layer->OnDisplayedWidgetChanged().AddWeakLambda(&Owner, [WeakLayer, WeakClosing, Handle, Schedule](UCommonActivatableWidget* Displayed)
		{
			if (Displayed && Displayed == WeakClosing.Get()) return;
			// Removing the current binding destroys its captures. Keep the continuation
			// on the call stack before unbinding this one-shot listener.
			const auto Continue = Schedule;
			if (auto* Stack = WeakLayer.Get()) Stack->OnDisplayedWidgetChanged().Remove(*Handle);
			Continue();
		});
	}
}

bool UPDUISubsystem::OpenStationLoadoutReview(UPDStationPrepWidget* Source, bool bReadyStep)
{
	auto* Station = FindOrCreateViewModel<UPDStationViewModel>();
	if (!IsInStation() || !Station || !(bReadyStep ? Station->CanReviewLoadout() : Station->CanToggleReady())) return false;
	const FName ReturnRegion = Source ? Source->GetDeparturePreviewRegion() : NAME_None;
	const FName ReviewedRegion = Station->GetSelectedRegionId();
	const TWeakObjectPtr<UWorld> OriginalWorld(GetWorld());
	auto* OwningPlayer = Source ? Source->GetOwningPlayer() : PrimaryLayout ? PrimaryLayout->GetOwningPlayer() : nullptr;
	const TWeakObjectPtr<APDPlayerController> OriginalController(Cast<APDPlayerController>(OwningPlayer));
	const auto OpenReview = [this, OriginalWorld, OriginalController, ReturnRegion, ReviewedRegion, bReadyStep, bReturnToPicker = Source != nullptr]()
	{
		if (OriginalWorld.Get() != GetWorld() || !IsInStation() || IsWindowOpen()) return false;
		auto* Model = FindOrCreateViewModel<UPDStationViewModel>();
		if (!Model || !(bReadyStep ? Model->CanReviewLoadout() : Model->CanToggleReady())) return false;
		auto* Controller = OriginalController.Get();
		if (!Controller || Controller->GetWorld() != GetWorld()) return false;
		// Keep the controller's ordinary inventory lifecycle, including its stash endpoint.
		Controller->RequestToggleInventory();
		const auto* Layer = PrimaryLayout ? PrimaryLayout->GetLayerStack(EPDUILayer::GameMenu) : nullptr;
		// AddWidget returns before the new screen becomes active. The ordinary
		// controller already remembers it; initialize the newly added stack entry.
		auto* Inventory = Layer && !Layer->GetWidgetList().IsEmpty() ? Cast<UPDInventoryScreenWidget>(Layer->GetWidgetList().Last()) : nullptr;
		if (!Inventory) { UE_LOG(LogPDUI, Warning, TEXT("Departure handoff did not create the inventory screen")); return false; }
		UE_LOG(LogPDUI, Display, TEXT("Departure handoff opened inventory. ReadyStep=%d"), bReadyStep);
		const TWeakObjectPtr<UPDInventoryScreenWidget> WeakInventory(Inventory);
		const TWeakObjectPtr<UPDStationViewModel> WeakModel(Model);
		const TSharedRef<bool> Submitted = MakeShared<bool>(false);
		const auto Update = [WeakInventory, WeakModel, ReviewedRegion]
		{
			auto* Screen = WeakInventory.Get(); const auto* VM = WeakModel.Get();
			if (!Screen || !VM) return;
			const bool bAllowed = VM->CanReviewLoadout() && (!VM->IsLocalHost() || VM->CanRequestHostDeparture());
			FText Reason = VM->GetNoticeText();
			if (const auto* Region = VM->GetSelectedRegion(); Reason.IsEmpty() && Region)
			{
				if (!Region->bAvailable) Reason = Region->UnavailableReason;
				else if (Region->Id != ReviewedRegion)
					Reason = FText::Format(INVTEXT("변경된 목적지 · {0}"), Region->Name);
			}
			Screen->SetDepartureReviewAction(INVTEXT("준비"), bAllowed, Reason);
		};
		if (bReadyStep) Inventory->ConfigureDepartureReview(FSimpleDelegate::CreateWeakLambda(this, [WeakInventory, WeakModel, Submitted]
		{
			auto* Screen = WeakInventory.Get(); auto* VM = WeakModel.Get();
			if (!Screen || !VM || !VM->CanReviewLoadout() || (VM->IsLocalHost() && !VM->CanRequestHostDeparture())) return;
			*Submitted = true;
			// Close the ordinary inventory/stash before asking the existing station API to ready/start.
			Screen->DeactivateWidget();
			if (VM->IsLocalHost()) VM->RequestHostDeparture(); else VM->RequestToggleReady();
		}));
		Model->OnStationViewChanged.AddWeakLambda(Inventory, Update);
		Update();
		Inventory->OnDeactivated().AddWeakLambda(this, [this, WeakInventory, WeakModel, Submitted, OriginalWorld, ReturnRegion, bReturnToPicker]
		{
			// The pooled screen can be reopened. Unbind once, after copying all return
			// state out of the current callback's storage.
			auto* UI = this;
			auto* Screen = WeakInventory.Get();
			auto* Model = WeakModel.Get();
			const bool bWasSubmitted = *Submitted;
			const auto ReturnWorld = OriginalWorld;
			const FName Region = ReturnRegion;
			const bool bReopenPicker = bReturnToPicker;
			if (Model) Model->OnStationViewChanged.RemoveAll(Screen);
			if (Screen) Screen->OnDeactivated().RemoveAll(UI);
			if (!bReopenPicker || bWasSubmitted || ReturnWorld.Get() != UI->GetWorld()) return;
			auto* Stack = UI->PrimaryLayout ? UI->PrimaryLayout->GetLayerStack(EPDUILayer::GameMenu) : nullptr;
			AfterDepartureLayerCloses(*UI, Stack, Screen, [UI, ReturnWorld, Region]
			{
				if (ReturnWorld.Get() != UI->GetWorld() || !UI->OpenStationPreparation()) return;
				const auto* Stack = UI->PrimaryLayout ? UI->PrimaryLayout->GetLayerStack(EPDUILayer::Menu) : nullptr;
				if (auto* Screen = Stack && !Stack->GetWidgetList().IsEmpty() ? Cast<UPDStationPrepWidget>(Stack->GetWidgetList().Last()) : nullptr) Screen->PreviewDepartureRegion(Region);
			});
		});
		return true;
	};
	if (!Source) return OpenReview();

	auto* SourceLayer = PrimaryLayout ? PrimaryLayout->GetLayerStack(EPDUILayer::Menu) : nullptr;
	AfterDepartureLayerCloses(*this, SourceLayer, Source, [OpenReview] { OpenReview(); });
	Source->DeactivateWidget();
	return true;
}
