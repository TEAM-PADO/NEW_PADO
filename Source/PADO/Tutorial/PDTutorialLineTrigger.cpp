#include "Tutorial/PDTutorialLineTrigger.h"

#include "Components/BoxComponent.h"
#include "Engine/DataTable.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Tutorial/PDTutorialSubsystem.h"
#include "UI/PDUILog.h"
#include "UI/Loading/PDLoadingScreenSubsystem.h"
#include "TimerManager.h"
#include "UI/Tutorial/PDTutorialHUDWidget.h"
#include "Inventory/PDInventoryComponent.h"

APDTutorialLineTrigger::APDTutorialLineTrigger()
{
	PrimaryActorTick.bCanEverTick = false;
	Trigger = CreateDefaultSubobject<UBoxComponent>(TEXT("Trigger"));
	Trigger->InitBoxExtent(FVector(300.f, 300.f, 200.f));
	Trigger->SetCollisionProfileName(TEXT("Trigger"));
	Trigger->SetGenerateOverlapEvents(true);
	Trigger->ShapeColor = FColor(80, 200, 255);
	SetRootComponent(Trigger);
}

void APDTutorialLineTrigger::BeginPlay()
{
	Super::BeginPlay();
	Trigger->OnComponentBeginOverlap.AddDynamic(this, &ThisClass::HandleBeginOverlap);
	if (bHideActorsOnBeginPlay) HideActors();
	if (bPlayOnStart)
	{
		GetWorldTimerManager().SetTimer(StartTimer, this, &ThisClass::PollPlayOnStart, 0.1f, true);
	}
}

void APDTutorialLineTrigger::PollPlayOnStart()
{
	if (bTriggered)
	{
		GetWorldTimerManager().ClearTimer(StartTimer);
		return;
	}
	if (bStartCountdown)
	{
		// 기다린 뒤 한 번 띄운다. 그 사이 상자를 밟아 이미 떴으면 위에서 끝난다.
		GetWorldTimerManager().ClearTimer(StartTimer);
		const APlayerController* Controller = GetGameInstance() ? GetGameInstance()->GetFirstLocalPlayerController(GetWorld()) : nullptr;
		TriggerFor(Controller ? Controller->GetPawn() : nullptr);
		return;
	}
	const UGameInstance* Instance = GetGameInstance();
	const APlayerController* Controller = Instance ? Instance->GetFirstLocalPlayerController(GetWorld()) : nullptr;
	const UPDLoadingScreenSubsystem* Loading = Instance ? Instance->GetSubsystem<UPDLoadingScreenSubsystem>() : nullptr;
	if (!Controller || !Controller->GetPawn() || (Loading && Loading->IsShowing())) return;
	bStartCountdown = true;
	GetWorldTimerManager().SetTimer(StartTimer, this, &ThisClass::PollPlayOnStart, FMath::Max(StartDelay, 0.01f), false);
}

void APDTutorialLineTrigger::HandleBeginOverlap(UPrimitiveComponent*, AActor* OtherActor, UPrimitiveComponent*, int32, bool, const FHitResult&)
{
	TriggerFor(Cast<APawn>(OtherActor));
}

bool APDTutorialLineTrigger::TriggerFor(APawn* Pawn)
{
	// 튜토리얼은 혼자 하는 맵이다. 화면을 가진 로컬 플레이어의 폰만 받는다.
	if (bTriggered || !Pawn || !Pawn->IsLocallyControlled()) return false;
	APlayerController* Controller = Cast<APlayerController>(Pawn->GetController());
	if (!Controller) return false;

	const bool bReminder = OnlyIfMissingItem.IsValid();
	if (bReminder)
	{
		// 이미 챙겼으면 안내할 일이 없다. 이후로도 띄우지 않는다.
		if (PawnHasItem(Pawn, OnlyIfMissingItem))
		{
			bTriggered = true;
			return false;
		}
		const double Now = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
		if (LastReminderTime >= 0.0 && Now - LastReminderTime < RepeatCooldown) return false;
		LastReminderTime = Now;
		bTriggered = !bRepeatWhileMissing;
	}
	else
	{
		bTriggered = true;
	}
	HideActors();

	UGameInstance* Instance = GetGameInstance();
	auto* Tutorial = Instance ? Instance->GetSubsystem<UPDTutorialSubsystem>() : nullptr;
	if (UPDTutorialHUDWidget* HUD = Tutorial ? Tutorial->FindOrCreateHUD(Controller) : nullptr)
	{
		const TArray<FPDTutorialLine> Lines = UPDTutorialSubsystem::ResolveLines(LineIds, LineTableOverride.LoadSynchronous());
		if (bReminder)
		{
			// 한 번 도착했던 목표(시체)라도 다시 가리키게 한다.
			for (const FPDTutorialLine& Line : Lines)
			{
				if (!Line.ObjectiveTag.IsNone()) HUD->ForgetReachedObjective(Line.ObjectiveTag);
			}
		}
		HUD->EnqueueLines(Lines);
	}
	else
	{
		UE_LOG(LogPDUI, Warning, TEXT("PD.Tutorial: %s triggered without a tutorial HUD."), *GetName());
	}
	return true;
}

bool APDTutorialLineTrigger::PawnHasItem(const APawn* Pawn, const FGameplayTag ItemId)
{
	const UPDInventoryComponent* Inventory = UPDInventoryComponent::FindForPawn(Pawn);
	if (!Inventory || !ItemId.IsValid()) return false;
	const auto Contains = [&ItemId](const TArray<FPDItemContainerEntry>& Entries)
	{
		return Entries.ContainsByPredicate([&ItemId](const FPDItemContainerEntry& Entry) { return Entry.Item.ItemId == ItemId && Entry.Item.Quantity > 0; });
	};
	return Contains(Inventory->GetEntries()) || Contains(Inventory->GetEquipmentEntries()) || Contains(Inventory->GetSafePocketEntries());
}

void APDTutorialLineTrigger::HideActors()
{
	for (const TSoftObjectPtr<AActor>& Soft : ActorsToHide)
	{
		if (AActor* Actor = Soft.Get()) Actor->SetActorHiddenInGame(true);
	}
}
