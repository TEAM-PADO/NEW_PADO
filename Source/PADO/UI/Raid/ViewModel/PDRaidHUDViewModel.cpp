#include "UI/Raid/ViewModel/PDRaidHUDViewModel.h"

#include "AbilitySystemGlobals.h"
#include "AbilitySystem/Attribute/PDHealthAttributeSet.h"
#include "AbilitySystem/Component/PDAbilitySystemComponent.h"
#include "Character/PDCharacterBase.h"
#include "Character/PDHealthComponent.h"
#include "Character/PDPlayerState.h"
#include "Engine/World.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Inventory/PDInventoryComponent.h"
#include "Item/Catalog/PDItemCatalog.h"
#include "Item/Catalog/PDItemCatalogSubsystem.h"
#include "Item/Component/PDHeldItemComponent.h"
#include "Item/Component/PDWeaponMagazineComponent.h"
#include "Item/Definition/PDItemDefinition.h"
#include "Item/PDWorldItemActor.h"
#include "UI/PDUISettings.h"

FText UPDRaidHUDViewModel::Text(FName Key)
{
	return FText::FromStringTable(TEXT("/Game/PADO/UI/Localization/ST_RaidHUD.ST_RaidHUD"), Key.ToString(), EStringTableLoadingPolicy::FindOrFullyLoad);
}

FPDRaidHUDItem UPDRaidHUDViewModel::MakeItem(FGameplayTag Id, int32 Count) const
{
	FPDRaidHUDItem Result;
	Result.ItemId = Id;
	Result.Count = Count;
	if (const UPDItemCatalog* Catalog = UPDItemCatalogSubsystem::GetCatalog(GetOwningPlayerController()))
	{
		if (const UPDItemDefinition* Definition = Catalog->FindDefinition(Id))
		{
			Result.Name = Definition->DisplayName;
			Result.Icon = Definition->Icon;
		}
	}
	if (Id.IsValid() && Result.Name.IsEmpty()) Result.Name = Text(TEXT("Item.Unknown"));
	return Result;
}

void UPDRaidHUDViewModel::Refresh()
{
	APlayerController* PC = GetOwningPlayerController();
	APDPlayerState* PS = PC ? PC->GetPlayerState<APDPlayerState>() : nullptr;
	const UPDHealthAttributeSet* Attributes = PS ? PS->GetHealthAttributes() : nullptr;
	UE_MVVM_SET_PROPERTY_VALUE(Health, Attributes ? Attributes->GetHealth() : 0.f);
	UE_MVVM_SET_PROPERTY_VALUE(MaxHealth, Attributes ? Attributes->GetMaxHealth() : 0.f);
	UPDInventoryComponent* Inventory = PS ? PS->GetInventoryComponent() : nullptr;
	UE_MVVM_SET_PROPERTY_VALUE(SelectedWeapon, Inventory ? Inventory->GetSelectedEquipmentSlot() : INDEX_NONE);
	UE_MVVM_SET_PROPERTY_VALUE(SelectedQuickslot, Inventory ? Inventory->GetSelectedQuickslot() : INDEX_NONE);
	Weapons.SetNum(2);
	Quickslots.SetNum(4);
	for (int32 I = 0; I < Weapons.Num(); ++I)
	{
		FPDItemInstance Instance;
		Weapons[I] = Inventory && Inventory->GetEquippedItem(I, Instance) ? MakeItem(Instance.ItemId, 1) : FPDRaidHUDItem();
	}
	for (int32 I = 0; I < Quickslots.Num(); ++I)
	{
		const FGameplayTag Id = Inventory ? Inventory->GetQuickslotItemId(I) : FGameplayTag();
		Quickslots[I] = MakeItem(Id, Inventory && Id.IsValid() ? Inventory->CountByItemId(Id) : 0);
	}
	UPDHeldItemComponent* Hand = PC && PC->GetPawn() ? PC->GetPawn()->FindComponentByClass<UPDHeldItemComponent>() : nullptr;
	APDWorldItemActor* Held = Hand ? Hand->GetHeldItem() : nullptr;
	if (Held != LastHeldItem.Get())
	{
		bAmmoListOpen = false;
		LastHeldItem = Held;
	}
	UPDWeaponMagazineComponent* Magazine = Held ? Held->GetMagazineComponent() : nullptr;
	bHasMagazine = Magazine != nullptr;
	LoadedAmmoId = Magazine ? Magazine->GetLoadedAmmoItemId() : FGameplayTag();
	UE_MVVM_SET_PROPERTY_VALUE(LoadedAmmo, Magazine ? Magazine->GetCurrentMagazineAmmo() : 0);
	UE_MVVM_SET_PROPERTY_VALUE(ReserveAmmo, Inventory && LoadedAmmoId.IsValid() ? Inventory->CountByItemId(LoadedAmmoId) : 0);
	UE_MVVM_SET_PROPERTY_VALUE(bReloading, Magazine && (Magazine->IsReloading() || Magazine->IsReloadRequested()));
	AmmoChoices.Reset();
	if (Inventory && Held && Magazine)
	{
		for (const FPDAmmoChoice& Choice : Inventory->GetAmmoChoices(Held->GetItemDefinition()))
		{
			if (Choice.Count > 0) AmmoChoices.Add(MakeItem(Choice.ItemId, Choice.Count));
		}
	}
	if (bAmmoListOpen && !AmmoChoices.ContainsByPredicate([this](const FPDRaidHUDItem& Choice) { return Choice.ItemId == CandidateAmmo; }))
	{
		// 사라진 후보를 다른 탄종으로 자동 확정하지 않는다.
		bAmmoListOpen = false;
	}
	APawn* SelfPawn = PC ? PC->GetPawn() : nullptr;
	const UPDHealthComponent* Life = SelfPawn ? SelfPawn->FindComponentByClass<UPDHealthComponent>() : nullptr;
	UE_MVVM_SET_PROPERTY_VALUE(bDowned, Life && Life->IsDowned());
	DownedHealth = bDowned ? Life->GetDownedHealth() : 0.f;
	MaxDownedHealth = Life ? Life->GetMaxDownedHealth() : 0.f;
	bBeingRevived = Life && Life->IsBeingRevived();
	RefreshTimedAction();
	Members.Reset();
	const AGameStateBase* GS = PC && PC->GetWorld() ? PC->GetWorld()->GetGameState() : nullptr;
	if (GS)
	{
		for (APlayerState* Other : GS->PlayerArray)
		{
			if (!IsValid(Other) || Other == PS) continue;
			FPDRaidHUDMember Member;
			Member.PlayerState = Other;
			Member.Name = FText::FromString(Other->GetPlayerName());
			if (const APDPlayerState* PDState = Cast<APDPlayerState>(Other))
			{
				if (const auto* Set = PDState->GetHealthAttributes())
				{
					Member.Health = Set->GetHealth();
					Member.MaxHealth = Set->GetMaxHealth();
				}
			}
			if (const auto* Status = MemberOverrides.Find(Other)) Member.Status = *Status;
			else if (const APawn* Pawn = Other->GetPawn())
			{
				if (const UPDHealthComponent* MemberLife = Pawn->FindComponentByClass<UPDHealthComponent>())
				{
					switch (MemberLife->GetLifeState())
					{
					case EPDLifeState::Alive: Member.Status = EPDRaidHUDMemberStatus::Alive; break;
					case EPDLifeState::Downed: Member.Status = EPDRaidHUDMemberStatus::Downed; break;
					case EPDLifeState::Dead: Member.Status = EPDRaidHUDMemberStatus::Dead; break;
					}
					Member.DownedHealth = MemberLife->GetDownedHealth();
					Member.MaxDownedHealth = MemberLife->GetMaxDownedHealth();
					Member.bBeingRevived = MemberLife->IsBeingRevived();
				}
			}
			Members.Add(Member);
		}
	}
	// 퇴장 직전에 제공한 상태는 PlayerArray에서 빠져도 해당 칸을 유지한다.
	for (const auto& Member : DepartedMembers)
	{
		if (!Members.ContainsByPredicate([&Member](const FPDRaidHUDMember& M) { return M.PlayerState == Member.PlayerState; }))
		{
			Members.Add(Member);
		}
	}
	if (SelectedExtraction.IsNone() && !Extractions.IsEmpty() && PC && PC->GetPawn())
	{
		const int32 Nearest = FindNearestExtraction(Extractions, PC->GetPawn()->GetActorLocation());
		if (Extractions.IsValidIndex(Nearest)) SelectedExtraction = Extractions[Nearest].Id;
	}
}

void UPDRaidHUDViewModel::AdvanceUI(float DeltaSeconds)
{
	HitFeedbackRemaining = FMath::Max(0.f, HitFeedbackRemaining - DeltaSeconds);
	ExtractionFoldRemaining -= DeltaSeconds;
	if (ExtractionFoldRemaining <= 0.f) bExtractionListOpen = false;
	NoticeRemaining -= DeltaSeconds;
	if (NoticeRemaining <= 0.f) Notice = FText::GetEmpty();
}

int32 UPDRaidHUDViewModel::FindNearestExtraction(const TArray<FPDRaidHUDExtraction>& Points, const FVector& Origin)
{
	int32 Result = INDEX_NONE;
	double Best = TNumericLimits<double>::Max();
	for (int32 I = 0; I < Points.Num(); ++I)
	{
		const double Distance = FVector::DistSquared(Origin, Points[I].Location);
		if (Points[I].Id.IsNone() || Distance >= Best) continue;
		Best = Distance;
		Result = I;
	}
	return Result;
}

void UPDRaidHUDViewModel::SetExtractionPoints(const TArray<FPDRaidHUDExtraction>& Points)
{
	const FPDRaidHUDExtraction* Old = GetSelectedExtraction();
	const FPDRaidHUDExtraction Previous = Old ? *Old : FPDRaidHUDExtraction();
	Extractions.Reset();
	for (const auto& Point : Points)
	{
		if (!Point.Id.IsNone() && !Extractions.ContainsByPredicate([&Point](const auto& P) { return P.Id == Point.Id; })) Extractions.Add(Point);
	}
	if (!Previous.Id.IsNone() && !Extractions.ContainsByPredicate([&Previous](const auto& P) { return P.Id == Previous.Id; }))
	{
		FPDRaidHUDExtraction Unavailable = Previous;
		Unavailable.bAvailable = false;
		Extractions.Add(Unavailable);
	}
	if (SelectedExtraction.IsNone())
	{
		const APlayerController* PC = GetOwningPlayerController();
		const APawn* Pawn = PC ? PC->GetPawn() : nullptr;
		if (Pawn)
		{
			const int32 Nearest = FindNearestExtraction(Extractions, Pawn->GetActorLocation());
			if (Extractions.IsValidIndex(Nearest)) SelectedExtraction = Extractions[Nearest].Id;
		}
	}
}

const FPDRaidHUDExtraction* UPDRaidHUDViewModel::GetSelectedExtraction() const
{
	return Extractions.FindByPredicate([this](const auto& Point) { return Point.Id == SelectedExtraction; });
}

void UPDRaidHUDViewModel::ToggleExtractionList()
{
	bAmmoListOpen = false;
	if (Extractions.IsEmpty()) return;
	if (bExtractionListOpen)
	{
		const int32 Index = Extractions.IndexOfByPredicate([this](const auto& Point) { return Point.Id == SelectedExtraction; });
		SelectedExtraction = Extractions[(Index + 1) % Extractions.Num()].Id;
	}
	bExtractionListOpen = true;
	ExtractionFoldRemaining = GetDefault<UPDUISettings>()->ExtractionListFoldSeconds;
}

void UPDRaidHUDViewModel::ToggleAmmoList()
{
	Refresh();
	bExtractionListOpen = false;
	if (bAmmoListOpen)
	{
		const FGameplayTag Requested = CandidateAmmo;
		bAmmoListOpen = false;
		// 같은 탄종 선택은 R 재장전과 다르다. 진행 중이면 예정 탄종 비교는 기존 서버 API가 처리한다.
		if (Requested == LoadedAmmoId && !bReloading) return;
		APlayerController* PC = GetOwningPlayerController();
		UPDHeldItemComponent* Hand = PC && PC->GetPawn() ? PC->GetPawn()->FindComponentByClass<UPDHeldItemComponent>() : nullptr;
		if ((!Hand || !Hand->TryReloadHeldItemWithAmmo(Requested)) && !bReloading)
		{
			Notice = Text(TEXT("Ammo.RequestRejected"));
			NoticeRemaining = 3.f;
		}
		return;
	}
	if (!bHasMagazine || AmmoChoices.IsEmpty())
	{
		Notice = Text(TEXT("Ammo.NoChoices"));
		NoticeRemaining = 3.f;
		return;
	}
	CandidateAmmo = AmmoChoices.ContainsByPredicate([this](const auto& C) { return C.ItemId == LoadedAmmoId; }) ? LoadedAmmoId : AmmoChoices[0].ItemId;
	bAmmoListOpen = true;
}

void UPDRaidHUDViewModel::CycleAmmo(int32 Direction)
{
	if (!bAmmoListOpen || AmmoChoices.IsEmpty()) return;
	const int32 Index = AmmoChoices.IndexOfByPredicate([this](const auto& C) { return C.ItemId == CandidateAmmo; });
	CandidateAmmo = AmmoChoices[(FMath::Max(0, Index) + (Direction > 0 ? 1 : AmmoChoices.Num() - 1)) % AmmoChoices.Num()].ItemId;
}

bool UPDRaidHUDViewModel::CancelLists()
{
	const bool bWasOpen = bAmmoListOpen || bExtractionListOpen;
	bAmmoListOpen = bExtractionListOpen = false;
	CandidateAmmo = FGameplayTag();
	return bWasOpen;
}

float UPDRaidHUDViewModel::GetCameraYaw() const
{
	const APlayerController* PC = GetOwningPlayerController();
	FVector Location = FVector::ZeroVector;
	FRotator Rotation = FRotator::ZeroRotator;
	if (PC) PC->GetPlayerViewPoint(Location, Rotation);
	return FRotator::ClampAxis(Rotation.Yaw);
}

int32 UPDRaidHUDViewModel::GetRemainingSeconds() const
{
	const APlayerController* PC = GetOwningPlayerController();
	const AGameStateBase* GS = PC && PC->GetWorld() ? PC->GetWorld()->GetGameState() : nullptr;
	return GS && HasRaidClock() ? FMath::Max(0, FMath::CeilToInt(RaidEndServerTime - GS->GetServerWorldTimeSeconds())) : 0;
}

void UPDRaidHUDViewModel::SetMemberStatus(APlayerState* Player, EPDRaidHUDMemberStatus Status)
{
	if (IsValid(Player))
	{
		if (Status == EPDRaidHUDMemberStatus::Unknown) MemberOverrides.Remove(Player);
		else MemberOverrides.Add(Player, Status);
		DepartedMembers.RemoveAll([Player](const auto& M) { return M.PlayerState == Player; });
		if (Status == EPDRaidHUDMemberStatus::Disconnected || Status == EPDRaidHUDMemberStatus::Extracted)
		{
			FPDRaidHUDMember Member;
			Member.PlayerState = Player;
			Member.Name = FText::FromString(Player->GetPlayerName());
			Member.Status = Status;
			DepartedMembers.Add(Member);
		}
	}
}

void UPDRaidHUDViewModel::OnWorldChanged()
{
	HitFeedbackRemaining = 0.f;
	bHeadshotFeedback = false;
	CancelLists();
	Extractions.Reset();
	MemberOverrides.Reset();
	DepartedMembers.Reset();
	SelectedExtraction = NAME_None;
	RaidEndServerTime = -1.;
	LastHeldItem.Reset();
	Notice = FText::GetEmpty();
	Refresh();
}

void UPDRaidHUDViewModel::NotifyConfirmedHit(bool bHeadshot)
{
	bHeadshotFeedback = bHeadshot;
	HitFeedbackRemaining = .18f;
	OnConfirmedHit.Broadcast();
}

void UPDRaidHUDViewModel::RefreshTimedAction()
{
	APlayerController* PC = GetOwningPlayerController();
	APawn* SelfPawn = PC ? PC->GetPawn() : nullptr;
	const UPDHealthComponent* Life = SelfPawn ? SelfPawn->FindComponentByClass<UPDHealthComponent>() : nullptr;
	const UPDHeldItemComponent* Hand = SelfPawn ? SelfPawn->FindComponentByClass<UPDHeldItemComponent>() : nullptr;
	const APDWorldItemActor* Held = Hand ? Hand->GetHeldItem() : nullptr;
	const UPDWeaponMagazineComponent* Magazine = Held ? Held->GetMagazineComponent() : nullptr;
	UE_MVVM_SET_PROPERTY_VALUE(bReloading, Magazine && (Magazine->IsReloading() || Magazine->IsReloadRequested()));
	float Remaining = 0.f;
	float Duration = 0.f;
	const UPDAbilitySystemComponent* AbilitySystem = Cast<UPDAbilitySystemComponent>(UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(SelfPawn));
	UE_MVVM_SET_PROPERTY_VALUE(bTimedAction, AbilitySystem && AbilitySystem->GetTimedActionProgress(Remaining, Duration) && Duration > 0.f);
	TimedActionRemaining = bTimedAction ? Remaining : 0.f;
	TimedActionDuration = bTimedAction ? Duration : 0.f;
	TimedActionLabel = FText::GetEmpty();
	if (bTimedAction)
	{
		// 시간 행동은 남은 시간만 알려 준다. 무엇인지는 지금 상태에서 고른다.
		if (Life && Life->IsReviving())
		{
			const APDCharacterBase* Target = Life->GetReviveTarget();
			const APlayerState* TargetState = Target ? Target->GetPlayerState() : nullptr;
			TimedActionLabel = FText::Format(Text(TEXT("Gauge.Revive")), TargetState ? FText::FromString(TargetState->GetPlayerName()) : Text(TEXT("Member.Unknown")));
		}
		else if (bReloading) TimedActionLabel = Text(TEXT("Gauge.Reload"));
		else if (const UPDItemDefinition* HeldDefinition = Held ? Held->GetItemDefinition() : nullptr)
			TimedActionLabel = FText::Format(Text(TEXT("Gauge.UseItem")), HeldDefinition->DisplayName);
		else TimedActionLabel = Text(TEXT("Gauge.Generic"));
	}
}
