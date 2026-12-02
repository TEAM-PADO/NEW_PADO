#include "Tutorial/PDTutorialLineTrigger.h"

#include "Components/BoxComponent.h"
#include "Engine/DataTable.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Tutorial/PDTutorialSubsystem.h"
#include "UI/PDUILog.h"
#include "UI/Tutorial/PDTutorialHUDWidget.h"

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
	bTriggered = true;
	HideActors();

	UGameInstance* Instance = GetGameInstance();
	auto* Tutorial = Instance ? Instance->GetSubsystem<UPDTutorialSubsystem>() : nullptr;
	if (UPDTutorialHUDWidget* HUD = Tutorial ? Tutorial->FindOrCreateHUD(Controller) : nullptr)
	{
		HUD->EnqueueLines(UPDTutorialSubsystem::ResolveLines(LineIds, LineTableOverride.LoadSynchronous()));
	}
	else
	{
		UE_LOG(LogPDUI, Warning, TEXT("PD.Tutorial: %s triggered without a tutorial HUD."), *GetName());
	}
	return true;
}

void APDTutorialLineTrigger::HideActors()
{
	for (const TSoftObjectPtr<AActor>& Soft : ActorsToHide)
	{
		if (AActor* Actor = Soft.Get()) Actor->SetActorHiddenInGame(true);
	}
}
