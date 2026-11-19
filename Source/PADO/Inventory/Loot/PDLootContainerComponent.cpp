#include "PADO/Inventory/Loot/PDLootContainerComponent.h"

#include "Engine/World.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerState.h"
#include "Net/UnrealNetwork.h"
#include "PADO/Inventory/Loot/PDLootTable.h"
#include "PADO/Item/Catalog/PDItemCatalog.h"
#include "PADO/Item/Catalog/PDItemCatalogSubsystem.h"
#include "PADO/Item/Definition/PDItemDefinition.h"
#include "PADO/Item/Trait/PDItemRevealHighlightTrait.h"
#include "TimerManager.h"

DEFINE_LOG_CATEGORY_STATIC(LogPDLootContainer, Log, All);

namespace PDLootContainer
{
	/** 확인이 끝났는지 보는 간격이다. 1초 확인에 비해 충분히 짧다. */
	constexpr float RevealCheckInterval = 0.05f;
}

UPDLootContainerComponent::UPDLootContainerComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	bWantsInitializeComponent = true;
	SetIsReplicatedByDefault(true);
}

void UPDLootContainerComponent::InitializeComponent()
{
	Super::InitializeComponent();

	// 한도는 서버가 정하고 내용과 함께 복제한다.
	if (HasServerAuthority())
	{
		State.Container = FPDItemContainer(SlotCapacity, FPDItemContainer::UnlimitedWeight);
	}
}

void UPDLootContainerComponent::BeginPlay()
{
	Super::BeginPlay();

	if (bRollLootAtBeginPlay && HasServerAuthority() && LootTable && State.Container.IsEmpty())
	{
		FRandomStream Random(FMath::Rand());
		ServerRollLoot(Random);
	}
}

void UPDLootContainerComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(RevealTimerHandle);
	}
	Viewers.Reset();
	Super::EndPlay(EndPlayReason);
}

void UPDLootContainerComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	// 함께 쓰는 보관함이라 모두에게 보낸다. 정체 확인 여부는 화면이 플레이어별 기록으로 가린다.
	DOREPLIFETIME(UPDLootContainerComponent, State);
}

bool UPDLootContainerComponent::IsRevealedFor(const APlayerState* Viewer, const FGuid& InstanceId) const
{
	const FPDLootRevealRecord* Record = FindRecord(Viewer);
	return Record && Record->Revealed.Contains(InstanceId);
}

bool UPDLootContainerComponent::GetRevealProgress(
	const APlayerState* Viewer,
	FGuid& OutInstanceId,
	float& OutRemaining) const
{
	OutInstanceId.Invalidate();
	OutRemaining = 0.0f;
	const FPDLootRevealRecord* Record = FindRecord(Viewer);
	if (!Record || !Record->Revealing.IsValid())
	{
		return false;
	}

	OutInstanceId = Record->Revealing;
	OutRemaining = FMath::Max(0.0f, Record->RevealEndServerTime - GetServerTime());
	return true;
}

bool UPDLootContainerComponent::IsViewedBy(const APlayerState* Viewer) const
{
	return Viewer && Viewers.ContainsByPredicate(
		[Viewer](const TWeakObjectPtr<APlayerState>& Candidate)
		{
			return Candidate.Get() == Viewer;
		});
}

EPDItemContainerResult UPDLootContainerComponent::ServerAddItem(const FPDItemInstance& Item)
{
	const UPDItemCatalog* Catalog = GetCatalog();
	if (!HasServerAuthority() || !Catalog)
	{
		return EPDItemContainerResult::InvalidRequest;
	}

	FPDItemContainer Plan = State.Container;
	const EPDItemContainerResult Result = Plan.TryAddAll(Item, *Catalog);
	if (Result == EPDItemContainerResult::Success)
	{
		ServerCommitContainer(MoveTemp(Plan));
	}
	return Result;
}

EPDItemContainerResult UPDLootContainerComponent::ServerCreateItem(FGameplayTag ItemId, int32 Quantity)
{
	return ServerAddItem(FPDItemInstance::MakeNew(ItemId, Quantity));
}

int32 UPDLootContainerComponent::ServerRollLoot(FRandomStream& Random)
{
	const UPDItemCatalog* Catalog = GetCatalog();
	if (!HasServerAuthority() || !LootTable || !Catalog)
	{
		if (HasServerAuthority() && LootTable)
		{
			UE_LOG(LogPDLootContainer, Warning, TEXT("'%s': 아이템 카탈로그가 없어 루트를 굴리지 못했습니다."), *GetNameSafe(GetOwner()));
		}
		return 0;
	}

	TArray<FPDItemInstance> Rolled;
	LootTable->Roll(*Catalog, Random, Rolled);

	FPDItemContainer Plan = State.Container;
	int32 Added = 0;
	for (const FPDItemInstance& Item : Rolled)
	{
		if (Plan.TryAddAll(Item, *Catalog) == EPDItemContainerResult::Success)
		{
			++Added;
		}
		else
		{
			UE_LOG(
				LogPDLootContainer,
				Warning,
				TEXT("'%s': 루트 '%s'가 낸 %s x%d를 담지 못해 버렸습니다. 칸 수를 늘리거나 테이블을 줄이세요."),
				*GetNameSafe(GetOwner()),
				*GetNameSafe(LootTable),
				*Item.ItemId.ToString(),
				Item.Quantity);
		}
	}

	ServerCommitContainer(MoveTemp(Plan));
	return Added;
}

void UPDLootContainerComponent::ServerBeginViewing(APlayerState* Viewer)
{
	if (!HasServerAuthority() || !Viewer)
	{
		return;
	}

	if (!IsViewedBy(Viewer))
	{
		Viewers.Add(Viewer);
	}

	AdvanceReveal(FindOrAddRecord(Viewer));
	MarkChanged();
	UpdateRevealTimer();
}

void UPDLootContainerComponent::ServerEndViewing(APlayerState* Viewer)
{
	if (!HasServerAuthority() || !Viewer)
	{
		return;
	}

	Viewers.RemoveAll(
		[Viewer](const TWeakObjectPtr<APlayerState>& Candidate)
		{
			return !Candidate.IsValid() || Candidate.Get() == Viewer;
		});

	// 확인 중이던 아이템은 다시 열면 처음부터 확인한다. 이미 드러난 아이템은 그대로다.
	if (FPDLootRevealRecord* Record = FindRecord(Viewer); Record && Record->Revealing.IsValid())
	{
		Record->Revealing.Invalidate();
		Record->RevealEndServerTime = 0.0f;
		MarkChanged();
	}
	UpdateRevealTimer();
}

EPDItemContainerResult UPDLootContainerComponent::PlanKnownInsertion(FPDItemContainer& Plan, const FPDItemInstance& Item,
	int32 TargetSlot, const UPDItemCatalog& Catalog, const APlayerState* Viewer, TArray<FGuid>& OutKnownIds) const
{
	if (!Viewer) return EPDItemContainerResult::InvalidRequest;
	if (TargetSlot != INDEX_NONE)
	{
		if (!Plan.IsValidSlotIndex(TargetSlot)) return EPDItemContainerResult::InvalidRequest;
		const auto* Target = Plan.FindBySlot(TargetSlot);
		if (Target && !IsRevealedFor(Viewer, Target->InstanceId)) return EPDItemContainerResult::InvalidRequest;
		if (!Target)
		{
			FPDItemContainer Temporary(1, 0.f);
			const auto Added = Temporary.TryAddAll(Item, Catalog);
			if (Added != EPDItemContainerResult::Success) return Added;
			const auto Result = FPDItemContainer::TryTransferToSlot(Temporary, 0, Plan, TargetSlot, Catalog);
			if (Result == EPDItemContainerResult::Success) OutKnownIds.AddUnique(Item.InstanceId);
			return Result;
		}
	}
	TSet<FGuid> Mergeable;
	for (const auto& Entry : Plan.GetEntries())
		if (IsRevealedFor(Viewer, Entry.Item.InstanceId)) Mergeable.Add(Entry.Item.InstanceId);
	TArray<FGuid> Changed;
	const auto Result = Plan.TryAddAll(Item, Catalog, &Mergeable, &Changed);
	if (Result == EPDItemContainerResult::Success)
		for (const auto& Id : Changed) OutKnownIds.AddUnique(Id);
	return Result;
}

void UPDLootContainerComponent::ServerRevealItemsFor(APlayerState* Viewer, const TArray<FGuid>& InstanceIds)
{
	if (!HasServerAuthority() || !Viewer || InstanceIds.IsEmpty()) return;
	auto& Record = FindOrAddRecord(Viewer);
	bool bChanged = false;
	for (const auto& Id : InstanceIds)
	{
		if (!State.Container.FindByInstanceId(Id) || Record.Revealed.Contains(Id)) continue;
		Record.Revealed.AddUnique(Id);
		bChanged = true;
		if (Record.Revealing == Id) Record.Revealing.Invalidate();
	}
	if (!bChanged) return;
	if (IsViewedBy(Viewer)) AdvanceReveal(Record);
	MarkChanged();
	UpdateRevealTimer();
}

void UPDLootContainerComponent::ServerRevealItemKindFor(APlayerState* Viewer, FGameplayTag ItemId)
{
	if (!HasServerAuthority() || !Viewer || !ItemId.IsValid())
	{
		return;
	}

	FPDLootRevealRecord& Record = FindOrAddRecord(Viewer);
	bool bChanged = false;
	for (const FPDItemContainerEntry& Entry : State.Container.GetEntries())
	{
		if (Entry.Item.ItemId == ItemId && !Record.Revealed.Contains(Entry.Item.InstanceId))
		{
			Record.Revealed.Add(Entry.Item.InstanceId);
			bChanged = true;
			if (Record.Revealing == Entry.Item.InstanceId)
			{
				Record.Revealing.Invalidate();
			}
		}
	}

	if (bChanged)
	{
		if (IsViewedBy(Viewer))
		{
			AdvanceReveal(Record);
		}
		MarkChanged();
	}
}

void UPDLootContainerComponent::ServerCommitContainer(FPDItemContainer&& NewContainer)
{
	if (!HasServerAuthority())
	{
		return;
	}

	State.Container = MoveTemp(NewContainer);
	PruneReveals();

	// 열어 보고 있는 플레이어는 새로 생긴 아이템이나 가져간 아이템에 맞춰 다음 확인을 고른다.
	for (FPDLootRevealRecord& Record : State.Reveals)
	{
		if (IsViewedBy(Record.Viewer))
		{
			AdvanceReveal(Record);
		}
	}
	MarkChanged();
	UpdateRevealTimer();
}

const UPDItemCatalog* UPDLootContainerComponent::GetCatalog() const
{
	return CatalogOverride ? CatalogOverride.Get() : UPDItemCatalogSubsystem::GetCatalog(this);
}

FVector UPDLootContainerComponent::GetAccessLocation() const
{
	const AActor* Owner = GetOwner();
	return Owner ? Owner->GetActorLocation() : FVector::ZeroVector;
}

void UPDLootContainerComponent::OnRep_State()
{
	OnContainerChanged.Broadcast();
}

bool UPDLootContainerComponent::HasServerAuthority() const
{
	const AActor* Owner = GetOwner();
	return Owner && Owner->HasAuthority() && GetNetMode() != NM_Client;
}

float UPDLootContainerComponent::GetServerTime() const
{
	const UWorld* World = GetWorld();
	if (!World)
	{
		return 0.0f;
	}

	const AGameStateBase* GameState = World->GetGameState();
	return GameState ? GameState->GetServerWorldTimeSeconds() : World->GetTimeSeconds();
}

FPDLootRevealRecord* UPDLootContainerComponent::FindRecord(const APlayerState* Viewer)
{
	return Viewer
		? State.Reveals.FindByPredicate([Viewer](const FPDLootRevealRecord& Record) { return Record.Viewer == Viewer; })
		: nullptr;
}

const FPDLootRevealRecord* UPDLootContainerComponent::FindRecord(const APlayerState* Viewer) const
{
	return Viewer
		? State.Reveals.FindByPredicate([Viewer](const FPDLootRevealRecord& Record) { return Record.Viewer == Viewer; })
		: nullptr;
}

FPDLootRevealRecord& UPDLootContainerComponent::FindOrAddRecord(APlayerState* Viewer)
{
	if (FPDLootRevealRecord* Existing = FindRecord(Viewer))
	{
		return *Existing;
	}

	FPDLootRevealRecord& Record = State.Reveals.AddDefaulted_GetRef();
	Record.Viewer = Viewer;
	return Record;
}

bool UPDLootContainerComponent::AdvanceReveal(FPDLootRevealRecord& Record)
{
	const UPDItemCatalog* Catalog = GetCatalog();
	const float Now = GetServerTime();
	bool bChanged = false;

	auto Reveal = [this, &Record, Catalog](const FPDItemInstance& Item)
	{
		Record.Revealed.AddUnique(Item.InstanceId);
		const UPDItemDefinition* Definition = Catalog ? Catalog->FindDefinition(Item.ItemId) : nullptr;
		const bool bHighlight = Definition && Definition->FindTrait<UPDItemRevealHighlightTrait>() != nullptr;
		OnItemRevealed.Broadcast(Record.Viewer, Item, bHighlight);
	};

	if (Record.Revealing.IsValid())
	{
		const FPDItemInstance* Item = State.Container.FindByInstanceId(Record.Revealing);
		if (!Item)
		{
			// 확인하던 아이템을 다른 사람이 가져갔다. 다음 아이템으로 넘어간다.
			Record.Revealing.Invalidate();
			bChanged = true;
		}
		else if (Now >= Record.RevealEndServerTime)
		{
			Record.Revealing.Invalidate();
			Reveal(*Item);
			bChanged = true;
		}
		else
		{
			return bChanged;
		}
	}

	if (!IsViewedBy(Record.Viewer))
	{
		return bChanged;
	}

	// 칸 순서대로 아직 모르는 아이템을 하나씩 확인한다. 빈 칸은 확인할 것이 없다.
	for (const FPDItemContainerEntry& Entry : State.Container.GetEntries())
	{
		if (Record.Revealed.Contains(Entry.Item.InstanceId))
		{
			continue;
		}

		if (RevealSecondsPerItem <= 0.0f)
		{
			Reveal(Entry.Item);
			bChanged = true;
			continue;
		}

		Record.Revealing = Entry.Item.InstanceId;
		Record.RevealEndServerTime = Now + RevealSecondsPerItem;
		return true;
	}
	return bChanged;
}

void UPDLootContainerComponent::HandleRevealTimer()
{
	bool bChanged = false;
	for (FPDLootRevealRecord& Record : State.Reveals)
	{
		if (Record.Revealing.IsValid())
		{
			bChanged |= AdvanceReveal(Record);
		}
	}

	if (bChanged)
	{
		MarkChanged();
	}
	UpdateRevealTimer();
}

void UPDLootContainerComponent::UpdateRevealTimer()
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	const bool bAnyRevealing = State.Reveals.ContainsByPredicate(
		[](const FPDLootRevealRecord& Record) { return Record.Revealing.IsValid(); });
	FTimerManager& Timers = World->GetTimerManager();
	if (bAnyRevealing && !Timers.IsTimerActive(RevealTimerHandle))
	{
		Timers.SetTimer(
			RevealTimerHandle,
			this,
			&UPDLootContainerComponent::HandleRevealTimer,
			PDLootContainer::RevealCheckInterval,
			true);
	}
	else if (!bAnyRevealing)
	{
		Timers.ClearTimer(RevealTimerHandle);
	}
}

void UPDLootContainerComponent::PruneReveals()
{
	State.Reveals.RemoveAll([](const FPDLootRevealRecord& Record) { return !Record.Viewer; });
	for (FPDLootRevealRecord& Record : State.Reveals)
	{
		Record.Revealed.RemoveAll(
			[this](const FGuid& InstanceId)
			{
				return !State.Container.FindByInstanceId(InstanceId);
			});
	}
}

void UPDLootContainerComponent::MarkChanged()
{
	++State.Revision;
	OnContainerChanged.Broadcast();
}
