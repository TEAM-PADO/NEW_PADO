#include "Core/Raid/PDRaidExtractionPoint.h"
#include "NPC/Service/PDServiceComponent.h"
#include "Core/Raid/PDRaidGameState.h"

#include "Components/BoxComponent.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/GameStateBase.h"
#include "PADO.h"

APDRaidExtractionPoint::APDRaidExtractionPoint()
{
	PrimaryActorTick.bCanEverTick = true;
	ExtractionBox = CreateDefaultSubobject<UBoxComponent>(TEXT("ExtractionBox"));
	SetRootComponent(ExtractionBox);
	ExtractionBox->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	ExtractionBox->SetCollisionResponseToAllChannels(ECR_Ignore);
	ExtractionBox->SetCollisionResponseToChannel(ECC_Pawn, ECR_Overlap);
	ExtractionBox->SetGenerateOverlapEvents(true);
}

void APDRaidExtractionPoint::BeginPlay()
{
	Super::BeginPlay();
	
	SetActorTickEnabled(CanDetectPlayers());
	
	if (CanDetectPlayers())
	{
		ExtractionBox->OnComponentBeginOverlap.AddUniqueDynamic(this, &APDRaidExtractionPoint::HandleBeginOverlap);
		ExtractionBox->OnComponentEndOverlap.AddUniqueDynamic(this, &APDRaidExtractionPoint::HandleEndOverlap);
		if (ExitId.IsNone() || !FMath::IsFinite(ExtractionDuration) || ExtractionDuration <= 0.0f)
		{
			UE_LOG(LogPDSession, Warning, TEXT("Extraction point %s requires an ExitId and a positive finite duration."), *GetName());
		}
	}
}

void APDRaidExtractionPoint::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	/** 취소 수신자가 overlap을 변경해도 이 액터에서 새 시작 요청을 발생시키지 않습니다. */
	bEndingPlay = true;
	ExtractionBox->OnComponentBeginOverlap.RemoveDynamic(this, &APDRaidExtractionPoint::HandleBeginOverlap);
	ExtractionBox->OnComponentEndOverlap.RemoveDynamic(this, &APDRaidExtractionPoint::HandleEndOverlap);
	TArray<TWeakObjectPtr<APlayerController>> Players;
	PlayerStays.GenerateKeyArray(Players);
	for (const TWeakObjectPtr<APlayerController>& Player : Players)
	{
		CancelPlayer(Player);
	}
	Super::EndPlay(EndPlayReason);
}

bool APDRaidExtractionPoint::CanDetectPlayers() const
{
	return !bEndingPlay && HasAuthority() && GetWorld() && GetNetMode() != NM_Client;
}

bool APDRaidExtractionPoint::IsCurrentStay(APlayerController* Controller, const FPlayerStay& Stay) const
{
	APawn* Pawn = Stay.Pawn.Get();
	UPrimitiveComponent* Root = IsValid(Pawn) ? Cast<UPrimitiveComponent>(Pawn->GetRootComponent()) : nullptr;
	return Root && ExtractionBox->IsOverlappingComponent(Root) && IsValid(Controller)
		&& Controller->GetPawn() == Pawn && Pawn->GetController() == Controller;
}

double APDRaidExtractionPoint::GetServerTime() const
{
	const UWorld* World = GetWorld();
	const AGameStateBase* State = World ? World->GetGameState() : nullptr;
	return State ? State->GetServerWorldTimeSeconds() : (World ? World->GetTimeSeconds() : 0.0);
}

bool APDRaidExtractionPoint::IsPlayerInside(APlayerController* PlayerController) const
{
	if (!CanDetectPlayers() || !IsValid(PlayerController))
	{
		return false;
	}
	const FPlayerStay* Stay = PlayerStays.Find(PlayerController);
	return Stay && IsCurrentStay(PlayerController, *Stay);
}

float APDRaidExtractionPoint::GetPlayerRemainingSeconds(APlayerController* PlayerController) const
{
	const double EndServerTime = GetPlayerEndServerTime(PlayerController);
	return EndServerTime > 0.0
		? static_cast<float>(FMath::Max(0.0, EndServerTime - GetServerTime())) : 0.0f;
}

double APDRaidExtractionPoint::GetPlayerEndServerTime(APlayerController* PlayerController) const
{
	if (!IsPlayerInside(PlayerController))
	{
		return 0.0;
	}
	const FPlayerStay& Stay = PlayerStays.FindChecked(PlayerController);
	return Stay.bStayCompleted ? 0.0 : Stay.EndServerTime;
}

void APDRaidExtractionPoint::TrackPlayer(APawn* Pawn)
{
	if (!CanDetectPlayers() || ExitId.IsNone() || !IsValid(Pawn) || Pawn->GetWorld() != GetWorld()
		|| !FMath::IsFinite(ExtractionDuration) || ExtractionDuration <= 0.0f)
	{
		return;
	}
	FPlayerStay Stay;
	APlayerController* Controller = Cast<APlayerController>(Pawn->GetController());
	Stay.Pawn = Pawn;
	Stay.EndServerTime = GetServerTime() + ExtractionDuration;
	if (!IsCurrentStay(Controller, Stay) || PlayerStays.Contains(Controller))
	{
		return;
	}
	/** 이벤트 수신 중 이탈하더라도 취소할 수 있도록 기록과 타이머를 먼저 등록합니다. */
	FPlayerStay& TrackedStay = PlayerStays.Add(Controller, Stay);
	const TWeakObjectPtr<APlayerController> RequestController = Controller;
	GetWorld()->GetTimerManager().SetTimer(TrackedStay.TimerHandle,
		FTimerDelegate::CreateUObject(this, &APDRaidExtractionPoint::CompletePlayerStay, RequestController),
		ExtractionDuration, false);
	UE_LOG(LogPDSession, Log,
		TEXT("[RaidExtraction][UIStartEvent] Point=%s ExitId=%s Controller=%s Pawn=%s Duration=%.2f EndServerTime=%.3f Bound=%d (server delegate; client delivery requires integration)"),
		*GetNameSafe(this), *ExitId.ToString(), *GetNameSafe(Controller), *GetNameSafe(Pawn),
		ExtractionDuration, Stay.EndServerTime, OnExtractionStartRequested.IsBound() ? 1 : 0);
	OnExtractionStartRequested.Broadcast(Controller, Pawn, ExitId, ExtractionDuration, Stay.EndServerTime);
	ReportQuestVisit(*Pawn);
}

void APDRaidExtractionPoint::RefreshQuestVisits()
{
	if(!CanDetectPlayers()) return;
	TArray<AActor*> Players;ExtractionBox->GetOverlappingActors(Players,APawn::StaticClass());
	for(auto* Actor:Players) if(auto* Pawn=Cast<APawn>(Actor)) ReportQuestVisit(*Pawn);
}

void APDRaidExtractionPoint::ReportQuestVisit(APawn& Pawn)
{
	if(!CanDetectPlayers()) return;
	if(auto* Service=UPDServiceComponent::Find(Pawn.GetPlayerState()))
		if(const auto* State=GetWorld()->GetGameState<APDRaidGameState>())
		{
			const auto* Participant=State->FindRaidParticipant(Pawn.GetPlayerState());
			if(!Participant || (Participant->State!=EPDRaidParticipantState::Active && Participant->State!=EPDRaidParticipantState::Extracting)) return;
			FGuid RaidId;int32 Players=0;const auto* Targets=Service->GetQuestTargets();
			if(Targets && State->TryGetRaidStartInfo(RaidId,Players)) for(FName Id:Targets->GetRowNames())
			{
				const auto* Target=Targets->FindRow<FPDQuestTargetData>(Id,TEXT("Quest exit visit"),false);
				if(Target && Target->Type==EPDQuestObjectiveType::Visit && Target->ExtractionId==ExitId) Service->RecordQuestVisit(Id,RaidId);
			}
		}
}

void APDRaidExtractionPoint::CancelPlayer(const TWeakObjectPtr<APlayerController>& Controller)
{
	FPlayerStay Stay;
	if (!PlayerStays.RemoveAndCopyValue(Controller, Stay))
	{
		return;
	}
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(Stay.TimerHandle);
	}
	/** 이미 발행한 체류 완료는 이후 이탈로 취소하지 않습니다. */
	if (!Stay.bStayCompleted)
	{
		UE_LOG(LogPDSession, Log,
			TEXT("[RaidExtraction][UICancelEvent] Point=%s ExitId=%s Controller=%s Pawn=%s Remaining=%.2f Bound=%d (timer cleared; UI should hide and reset)"),
			*GetNameSafe(this), *ExitId.ToString(), *GetNameSafe(Controller.Get()), *GetNameSafe(Stay.Pawn.Get()),
			FMath::Max(0.0, Stay.EndServerTime - GetServerTime()), OnExtractionCancelRequested.IsBound() ? 1 : 0);
		OnExtractionCancelRequested.Broadcast(Controller.Get(), Stay.Pawn.Get(), ExitId);
	}
}

void APDRaidExtractionPoint::CompletePlayerStay(TWeakObjectPtr<APlayerController> Controller)
{
	if (!CanDetectPlayers())
	{
		return;
	}
	FPlayerStay* Stay = PlayerStays.Find(Controller);
	if (!Stay || Stay->bStayCompleted)
	{
		return;
	}
	if (!IsCurrentStay(Controller.Get(), *Stay))
	{
		CancelPlayer(Controller);
		return;
	}
	/** 이탈까지 기록을 유지하여 같은 체류에서 타이머가 다시 시작되지 않게 합니다. */
	Stay->bStayCompleted = true;
	UE_LOG(LogPDSession, Log,
		TEXT("[RaidExtraction][StayCompletedEvent] Point=%s ExitId=%s Controller=%s Pawn=%s Bound=%d (stay requirement met; final extraction success requires server validation)"),
		*GetNameSafe(this), *ExitId.ToString(), *GetNameSafe(Controller.Get()), *GetNameSafe(Stay->Pawn.Get()),
		OnExtractionStayCompleted.IsBound() ? 1 : 0);
	OnExtractionStayCompleted.Broadcast(Controller.Get(), Stay->Pawn.Get(), ExitId);
}

void APDRaidExtractionPoint::HandleBeginOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor,
	UPrimitiveComponent* OtherComponent, int32 OtherBodyIndex, bool bFromSweep, const FHitResult& SweepResult)
{
	APawn* Pawn = Cast<APawn>(OtherActor);
	/** 메시와 무기의 overlap은 캡슐의 진입·이탈 기록에 영향을 주지 않습니다. */
	if (TracksPlayersOnOverlap() && Pawn && OtherComponent == Pawn->GetRootComponent())
	{
		TrackPlayer(Pawn);
	}
}

void APDRaidExtractionPoint::HandleEndOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor,
	UPrimitiveComponent* OtherComponent, int32 OtherBodyIndex)
{
	APawn* Pawn = Cast<APawn>(OtherActor);
	if (CanDetectPlayers() && Pawn && OtherComponent == Pawn->GetRootComponent())
	{
		TWeakObjectPtr<APlayerController> RequestController;
		bool bFoundStay = false;
		for (const auto& Entry : PlayerStays)
		{
			if (Entry.Value.Pawn.Get() == Pawn)
			{
				RequestController = Entry.Key;
				bFoundStay = true;
				break;
			}
		}
		if (bFoundStay)
		{
			CancelPlayer(RequestController);
		}
	}
}

void APDRaidExtractionPoint::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!CanDetectPlayers())
	{
		return;
	}
	/** Controller 교체·해제, Pawn 파괴처럼 EndOverlap만으로 놓칠 수 있는 기록도 취소합니다. */
	TArray<TWeakObjectPtr<APlayerController>> CancelledPlayers;
	for (const auto& Entry : PlayerStays)
	{
		if (!IsCurrentStay(Entry.Key.Get(), Entry.Value))
		{
			CancelledPlayers.Add(Entry.Key);
		}
	}
	for (const TWeakObjectPtr<APlayerController>& Player : CancelledPlayers)
	{
		CancelPlayer(Player);
		if (!CanDetectPlayers())
		{
			return;
		}
	}
	/** BeginPlay 전에 겹쳐 있거나 영역 안에서 Controller 초기화가 끝난 플레이어도 감지합니다. */
	if (!TracksPlayersOnOverlap())
	{
		return;
	}
	TArray<UPrimitiveComponent*> Components;
	ExtractionBox->GetOverlappingComponents(Components);
	for (UPrimitiveComponent* Component : Components)
	{
		APawn* Pawn = IsValid(Component) ? Cast<APawn>(Component->GetOwner()) : nullptr;
		if (Pawn && Component == Pawn->GetRootComponent())
		{
			TrackPlayer(Pawn);
			if (!CanDetectPlayers())
			{
				return;
			}
		}
	}
}
