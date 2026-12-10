#include "UI/Raid/ViewModel/PDRaidHUDViewModel.h"

#include "AbilitySystemGlobals.h"
#include "AbilitySystem/Attribute/PDHealthAttributeSet.h"
#include "AbilitySystem/Component/PDAbilitySourceComponent.h"
#include "AbilitySystem/Component/PDAbilitySystemComponent.h"
#include "AbilitySystem/Tag/PDAbilityGameplayTags.h"
#include "AbilitySystem/Definition/PDAbilityDefinition.h"
#include "AbilitySystem/Definition/PDFireActionDefinition.h"
#include "AbilitySystem/Interface/PDAimStateProvider.h"
#include "AbilitySystem/Targeting/PDActionTargeting.h"
#include "AbilitySystem/Targeting/PDAimLineTraceTargeting.h"
#include "Engine/LocalPlayer.h"
#include "EnhancedInputSubsystems.h"
#include "InputAction.h"
#include "Character/PDCharacterBase.h"
#include "Character/PDFirstPersonAimComponent.h"
#include "Character/PDHealthComponent.h"
#include "Character/PDPlayerState.h"
#include "Core/Raid/PDRaidGameState.h"
#include "Engine/World.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Inventory/PDInventoryComponent.h"
#include "Item/Catalog/PDItemCatalog.h"
#include "Item/Catalog/PDItemCatalogSubsystem.h"
#include "TPSCharacterBase.h"
#include "Item/Component/PDHeldItemComponent.h"
#include "Item/Component/PDWeaponMagazineComponent.h"
#include "Item/Definition/PDItemDefinition.h"
#include "Item/Tag/PDItemGameplayTags.h"
#include "Item/Trait/PDItemMagazineTrait.h"
#include "Item/PDWorldItemActor.h"
#include "Settings/PDGameUserSettings.h"
#include "UI/HUD/PDHUDSettings.h"
#include "UI/PDUISettings.h"
#include "UI/PDUISubsystem.h"
#include "Tutorial/PDTutorialSubsystem.h"
#include "Interaction/Component/PDInteractionComponent.h"

namespace PDRaidHUDViewModel
{
	EPDRaidHUDMemberStatus ParticipantStatus(const FPDRaidParticipant* Result, EPDRaidHUDMemberStatus Fallback)
	{
		if (!Result) return Fallback;
		switch (Result->State)
		{
		case EPDRaidParticipantState::Extracting: return EPDRaidHUDMemberStatus::Extracting;
		case EPDRaidParticipantState::Extracted: return EPDRaidHUDMemberStatus::Extracted;
		case EPDRaidParticipantState::Failed: return Result->bLeaving ? EPDRaidHUDMemberStatus::Left : EPDRaidHUDMemberStatus::Dead;
		default: return Fallback;
		}
	}

	/** 소생받지 못하면 사망까지 남은 초다. 소생 중에는 감소가 멈추고, 감소량을 모르면 -1이다. */
	float DownedSecondsOf(const UPDHealthComponent& Life)
	{
		const float Drain = Life.GetDownedHealthDrainPerSecond();
		return !Life.IsBeingRevived() && Drain > 0.f ? Life.GetDownedHealth() / Drain : -1.f;
	}

	/** 맵 이동 중 같은 사람의 PlayerState가 바뀌어도 계정 ID나 PlayerId로 한 사람으로 본다. */
	bool IsSameMember(const FPDRaidHUDMember& A, const FPDRaidHUDMember& B)
	{
		if (A.PlayerState && A.PlayerState == B.PlayerState) return true;
		if (A.UniqueId.IsValid() && B.UniqueId.IsValid()) return A.UniqueId == B.UniqueId;
		return A.PlayerId != 0 && A.PlayerId == B.PlayerId;
	}

	/**
	 * 이 화면을 보는 플레이어 자신의 PlayerState인지 판정한다. 맵 이동 직후 클라이언트에서는 새 PlayerState가
	 * PlayerArray에 먼저 들어오고 PC->PlayerState 복제가 늦게 올 수 있다. 그 사이 자신이 동료로 잡혔다가
	 * 다음 갱신에서 빠지면 "연결 끊김" 칸으로 남으므로, 소유 컨트롤러와 로컬 계정 ID로도 자신을 가려낸다.
	 */
	bool IsLocalSelf(const APlayerState* Other, const APlayerController* PC, const APlayerState* Self)
	{
		if (!Other) return false;
		if (Other == Self) return true;
		if (Self && Other->GetPlayerId() != 0 && Other->GetPlayerId() == Self->GetPlayerId()) return true;
		if (PC && Other->GetOwner() == PC) return true;
		const ULocalPlayer* Local = PC ? PC->GetLocalPlayer() : nullptr;
		const FUniqueNetIdRepl LocalId = Local ? Local->GetPreferredUniqueNetId() : FUniqueNetIdRepl();
		return LocalId.IsValid() && Other->GetUniqueId().IsValid() && Other->GetUniqueId() == LocalId;
	}

	bool IsLocalSelfMember(const FPDRaidHUDMember& Member, const APlayerController* PC, const APlayerState* Self)
	{
		if (Member.PlayerState && IsLocalSelf(Member.PlayerState, PC, Self)) return true;
		if (Self && Member.PlayerId != 0 && Member.PlayerId == Self->GetPlayerId()) return true;
		const ULocalPlayer* Local = PC ? PC->GetLocalPlayer() : nullptr;
		const FUniqueNetIdRepl LocalId = Local ? Local->GetPreferredUniqueNetId() : FUniqueNetIdRepl();
		return LocalId.IsValid() && Member.UniqueId.IsValid() && Member.UniqueId == LocalId;
	}
}
using PDRaidHUDViewModel::DownedSecondsOf;
using PDRaidHUDViewModel::IsSameMember;
using PDRaidHUDViewModel::IsLocalSelf;
using PDRaidHUDViewModel::IsLocalSelfMember;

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

FKey UPDRaidHUDViewModel::FindActionKey(const TSoftObjectPtr<UInputAction>& Configured, const TCHAR* DefaultPath, const FKey& Fallback) const
{
	const ULocalPlayer* Player = GetOwningLocalPlayer();
	const UEnhancedInputLocalPlayerSubsystem* Input = Player ? Player->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>() : nullptr;
	const UInputAction* Action = Configured.IsNull() ? LoadObject<UInputAction>(nullptr, DefaultPath) : Configured.LoadSynchronous();
	if (Input && Action)
	{
		for (const FKey& Key : Input->QueryKeysMappedToAction(Action))
		{
			if (Key.IsValid() && !Key.IsGamepadKey()) return Key;
		}
	}
	return Fallback;
}

UPDRaidHUDViewModel::FReticle UPDRaidHUDViewModel::GetReticle() const
{
	const APlayerController* PC = GetOwningPlayerController();
	const auto* Character = PC && !PC->IsInState(NAME_Spectating) ? Cast<APDCharacterBase>(PC->GetPawn()) : nullptr;
	const UPDHeldItemComponent* Hand = Character && Character->IsAlive() ? Character->GetHeldItemComponent() : nullptr;
	const APDWorldItemActor* Held = Hand ? Hand->GetHeldItem() : nullptr;
	const UPDItemDefinition* Definition = Held ? Held->GetItemDefinition() : nullptr;
	const auto* Fire = Definition ? Cast<UPDFireActionDefinition>(Definition->UseAction) : nullptr;
	const auto* Targeting = Fire ? Cast<UPDAimLineTraceTargeting>(Fire->ActionTargeting) : nullptr;
	if (!Targeting)
	{
		return {};
	}
	// 조준경으로 1인칭 정조준 중이면 조준경의 조준선이 십자선을 대신한다.
	if (const auto* TPS = Cast<ATPSCharacterBase>(Character))
	{
		if (const UPDFirstPersonAimComponent* FirstPerson = TPS->GetFirstPersonAimComponent();
			FirstPerson && FirstPerson->IsFirstPersonViewActive())
		{
			FReticle Hidden;
			Hidden.bHidden = true;
			return Hidden;
		}
	}
	const bool bCircular = GetDefault<UPDHUDSettings>()->CircularReticleWeapons.Contains(Definition->ItemId);
	const bool bSniperCrosshair = !bCircular && Definition->ItemId == TAG_PD_Item_Id_Weapon_SniperRifle;
	const auto* AimProvider = bSniperCrosshair ? Cast<IPDAimStateProvider>(Character) : nullptr;
	// 견착 진입 시 스나이퍼의 HUD 간격을 줄여 자세 변화를 표시한다.
	const float DisplayScale = AimProvider && AimProvider->GetAimState() == EPDAimState::Shouldered ? 0.7f : 1.f;
	FReticle Reticle{Targeting->GetSpreadHalfAngleDegrees(Character) * DisplayScale, bCircular, bSniperCrosshair};

	// 총을 쏠 수 있는 조준 단계에서만 본다. 평상시에는 총을 내려 들어 총구가 조준선과 무관하다.
	// 벽에 막혀 총을 내린 동안에도 발사가 막히고 총구가 조준 자세에서 벗어나 있으므로 표시하지 않는다.
	if (const auto* ShotAim = Cast<IPDAimStateProvider>(Character); ShotAim && ShotAim->GetAimState() != EPDAimState::Idle)
	{
		FPDActionTargetingContext Context;
		Context.SourceActor = PC->GetPawn();
		Context.SourceObject = Held->GetAbilitySourceComponent();
		FHitResult Obstruction;
		if (Targeting->FindShotObstruction(Context, Obstruction) && !Character->GetHeldItemComponent()->IsFireObstructed())
		{
			Reticle.bShotObstructed = true;
			Reticle.ShotObstructionLocation = Obstruction.ImpactPoint;
			Reticle.ShotObstructionDistance = FVector::Dist(Character->GetActorLocation(), Obstruction.ImpactPoint);
		}
	}
	return Reticle;
}

void UPDRaidHUDViewModel::Refresh()
{
	APlayerController* PC = GetOwningPlayerController();
	APDPlayerState* PS = PC ? PC->GetPlayerState<APDPlayerState>() : nullptr;
	SelfPlayerState = PS;
	SelfName = PS ? FText::FromString(PS->GetPlayerName()) : FText::GetEmpty();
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
		QuickSwitchTarget = FGameplayTag();
		LastHeldItem = Held;
	}
	UPDWeaponMagazineComponent* Magazine = Held ? Held->GetMagazineComponent() : nullptr;
	bHasMagazine = Magazine != nullptr;
	LoadedAmmoId = Magazine ? Magazine->GetLoadedAmmoItemId() : FGameplayTag();
	UE_MVVM_SET_PROPERTY_VALUE(LoadedAmmo, Magazine ? Magazine->GetCurrentMagazineAmmo() : 0);
	ReserveAmmoId = LoadedAmmoId;
	if (!ReserveAmmoId.IsValid() && Inventory && Held && Magazine)
	{
		const UPDItemDefinition* Definition = Held->GetItemDefinition();
		if (const auto* Trait = Definition ? Definition->FindTrait<UPDItemMagazineTrait>() : nullptr)
			ReserveAmmoId = Inventory->ResolveReloadAmmo(*Trait, LoadedAmmo, LoadedAmmoId, FGameplayTag());
	}
	UE_MVVM_SET_PROPERTY_VALUE(ReserveAmmo, Inventory && ReserveAmmoId.IsValid() ? Inventory->CountByItemId(ReserveAmmoId) : 0);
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
	DownedSeconds = bDowned ? DownedSecondsOf(*Life) : -1.f;
	// 동료에게도 쓸 수 있는 아이템(회복품 등)이면 자신·동료 사용 키를 안내한다. 코어의 동료 사용 판정과 같은 기준이다.
	const UPDItemDefinition* HeldDefinition = Held ? Held->GetItemDefinition() : nullptr;
	const UPDAbilityDefinition* UseAction = HeldDefinition ? HeldDefinition->UseAction.Get() : nullptr;
	const UPDActionTargeting* UseTargeting = UseAction ? UseAction->ActionTargeting.Get() : nullptr;
	bShowUseHints = UseTargeting && UseTargeting->AcceptsActivationTarget() && Life && Life->IsAlive();
	if (bShowUseHints)
	{
		const UPDUISettings* Settings = GetDefault<UPDUISettings>();
		SelfUseKey = FindActionKey(Settings->HeldItemSelfUseAction, TEXT("/Game/PADO/Player/Input/IA_Attack.IA_Attack"), EKeys::LeftMouseButton);
		TeammateUseKey = FindActionKey(Settings->HeldItemTeammateUseAction, TEXT("/Game/PADO/Player/Input/IA_UseOnTeammate.IA_UseOnTeammate"), EKeys::RightMouseButton);
	}
	// 무기 HUD 위 키 안내다. 지도는 UI 설정의 지도 키, 나머지는 플레이어 입력 매핑(키 재설정 포함)에서 읽는다.
	{
		const UPDUISettings* Settings = GetDefault<UPDUISettings>();
		KeyHints.Reset();
		// 튜토리얼에서는 지도·손전등 키 안내를 숨긴다. 다른 레벨에서는 그대로 보인다.
		if (!UPDTutorialSubsystem::IsTutorialWorld(PC))
		{
			KeyHints.Emplace(Settings->MapKey, Text(TEXT("Hint.Map")));
			KeyHints.Emplace(FindActionKey(TSoftObjectPtr<UInputAction>(), TEXT("/Game/PADO/Player/Input/IA_Flashlight.IA_Flashlight"), EKeys::F), Text(TEXT("Hint.Flashlight")));
		}
		BreathKey = FindActionKey(TSoftObjectPtr<UInputAction>(), TEXT("/Game/PADO/GASP/Input/IA_Sprint.IA_Sprint"), EKeys::LeftShift);
	}
	RefreshTimedAction();
	RefreshRevivePrompt();
	Members.Reset();
	const AGameStateBase* GS = PC && PC->GetWorld() ? PC->GetWorld()->GetGameState() : nullptr;
	const APDRaidGameState* Raid = Cast<APDRaidGameState>(GS);
	SelfStatus = PDRaidHUDViewModel::ParticipantStatus(Raid ? Raid->FindRaidParticipant(PS) : nullptr,
		Life ? (Life->IsDowned() ? EPDRaidHUDMemberStatus::Downed : Life->IsAlive() ? EPDRaidHUDMemberStatus::Alive : EPDRaidHUDMemberStatus::Dead)
		: EPDRaidHUDMemberStatus::Unknown);
	if (GS)
	{
		for (APlayerState* Other : GS->PlayerArray)
		{
			// 본인의 이전·새 PlayerState가 잠시 함께 있거나 PC->PlayerState가 아직 비어 있어도 동료로 보이지 않게 한다.
			if (!IsValid(Other) || IsLocalSelf(Other, PC, PS)) continue;
			FPDRaidHUDMember Member;
			Member.PlayerState = Other;
			Member.PlayerId = Other->GetPlayerId();
			Member.UniqueId = Other->GetUniqueId();
			Member.Name = FText::FromString(Other->GetPlayerName());
			if (const APDPlayerState* PDState = Cast<APDPlayerState>(Other))
			{
				if (const auto* Set = PDState->GetHealthAttributes())
				{
					Member.Health = Set->GetHealth();
					Member.MaxHealth = Set->GetMaxHealth();
					// PlayerState health remains relevant even when the remote pawn is not replicated nearby.
					if (Member.MaxHealth > 0.f && Member.Health > 0.f) Member.Status = EPDRaidHUDMemberStatus::Alive;
				}
				if (const auto* ASC = PDState->GetAbilitySystemComponent())
				{
					if (ASC->HasMatchingGameplayTag(TAG_PD_State_Dead)) Member.Status = EPDRaidHUDMemberStatus::Dead;
					else if (ASC->HasMatchingGameplayTag(TAG_PD_State_Downed)) Member.Status = EPDRaidHUDMemberStatus::Downed;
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
					Member.DownedSeconds = MemberLife->IsDowned() ? DownedSecondsOf(*MemberLife) : -1.f;
				}
			}
			// 레이드에서는 서버가 확정한 탈출·실패 결과가 체력 상태보다 앞선다. 진행 중이면 체력 상태를 그대로 쓴다.
			const FPDRaidParticipant* Result = Raid && !MemberOverrides.Contains(Other) ? Raid->FindRaidParticipant(Other) : nullptr;
			Member.Status = PDRaidHUDViewModel::ParticipantStatus(Result, Member.Status);
			// 이전·새 PlayerState가 함께 있으면 폰이 붙은 쪽 하나만 보여 준다.
			if (FPDRaidHUDMember* Existing = Members.FindByPredicate([&Member](const FPDRaidHUDMember& M) { return IsSameMember(M, Member); }))
			{
				if (!Existing->PlayerState->GetPawn() && Other->GetPawn()) *Existing = Member;
				continue;
			}
			Members.Add(Member);
		}
	}
	// 연결 끊김으로 남긴 사람이 새 PlayerState로 다시 보이면(맵 이동) 남긴 칸을 지운다.
	// 이전 갱신에서 자신이 동료로 잘못 잡혀 남은 칸도 지운다.
	DepartedMembers.RemoveAll([this, PC, PS](const FPDRaidHUDMember& Departed)
	{
		return IsLocalSelfMember(Departed, PC, PS) || Members.ContainsByPredicate([&Departed](const FPDRaidHUDMember& M)
		{
			return M.PlayerState != Departed.PlayerState && IsSameMember(M, Departed);
		});
	});
	LastRaidMembers.RemoveAll([PC, PS](const FPDRaidHUDMember& Previous) { return IsLocalSelfMember(Previous, PC, PS); });
	// 자신의 PlayerState가 아직 복제되지 않았으면 명단 비교를 미룬다. 이때 빠진 사람을 연결 끊김으로 확정하지 않는다.
	if (Raid && PS)
	{
		// 서버 명단에서 사라진 동료(연결 종료)는 마지막 이름으로 칸을 남긴다. 이미 탈출했으면 탈출 완료를 유지한다.
		for (const FPDRaidHUDMember& Previous : LastRaidMembers)
		{
			const bool bStillListed = Members.ContainsByPredicate([&Previous](const FPDRaidHUDMember& M) { return IsSameMember(M, Previous); });
			const bool bAlreadyDeparted = DepartedMembers.ContainsByPredicate([&Previous](const FPDRaidHUDMember& M) { return IsSameMember(M, Previous); });
			if (!bStillListed && !bAlreadyDeparted)
			{
				FPDRaidHUDMember& Departed = DepartedMembers.Add_GetRef(Previous);
				Departed.Status = Previous.Status == EPDRaidHUDMemberStatus::Extracted ? EPDRaidHUDMemberStatus::Extracted : EPDRaidHUDMemberStatus::Disconnected;
				Departed.DownedSeconds = -1.f;
			}
		}
		LastRaidMembers = Members;
	}
	// 퇴장 직전에 제공한 상태는 PlayerArray에서 빠져도 해당 칸을 유지한다.
	for (const auto& Member : DepartedMembers)
	{
		if (!Members.ContainsByPredicate([&Member](const FPDRaidHUDMember& M) { return IsSameMember(M, Member); }))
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
	for (FDamageNumber& Number : DamageNumbers) Number.Remaining -= DeltaSeconds;
	DamageNumbers.RemoveAll([](const FDamageNumber& Number) { return Number.Remaining <= 0.f; });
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

void UPDRaidHUDViewModel::QuickSwitchAmmo()
{
	Refresh();
	bExtractionListOpen = false;
	bAmmoListOpen = false;
	if (!bHasMagazine) return;
	// 기준은 장전된 탄종이다. 빈 탄창이면 R이 넣을 탄종을 기준으로 삼는다.
	// 재장전 중에는 장전된 탄종이 아직 옛것이므로, 방금 요청한 탄종의 다음으로 넘겨야 연타가 순환한다.
	if (!bReloading) QuickSwitchTarget = FGameplayTag();
	const FGameplayTag Current = QuickSwitchTarget.IsValid() ? QuickSwitchTarget
		: LoadedAmmoId.IsValid() ? LoadedAmmoId : ReserveAmmoId;
	const int32 Index = AmmoChoices.IndexOfByPredicate([&Current](const auto& C) { return C.ItemId == Current; });
	const FPDRaidHUDItem* Next = nullptr;
	for (int32 Step = 1; Step <= AmmoChoices.Num(); ++Step)
	{
		const FPDRaidHUDItem& Choice = AmmoChoices[(FMath::Max(Index, -1) + Step + AmmoChoices.Num()) % AmmoChoices.Num()];
		if (Choice.ItemId != Current) { Next = &Choice; break; }
	}
	if (!Next)
	{
		Notice = Text(AmmoChoices.IsEmpty() ? TEXT("Ammo.NoChoices") : TEXT("Ammo.NoOther"));
		NoticeRemaining = 2.f;
		return;
	}
	APlayerController* PC = GetOwningPlayerController();
	UPDHeldItemComponent* Hand = PC && PC->GetPawn() ? PC->GetPawn()->FindComponentByClass<UPDHeldItemComponent>() : nullptr;
	if (Hand && Hand->TryReloadHeldItemWithAmmo(Next->ItemId))
	{
		QuickSwitchTarget = Next->ItemId;
		Notice = FText::Format(Text(TEXT("Ammo.Switched")), Next->Name);
		NoticeRemaining = 1.5f;
	}
	else if (!bReloading)
	{
		Notice = Text(TEXT("Ammo.RequestRejected"));
		NoticeRemaining = 3.f;
	}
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
			Member.PlayerId = Player->GetPlayerId();
			Member.Name = FText::FromString(Player->GetPlayerName());
			Member.Status = Status;
			DepartedMembers.Add(Member);
		}
	}
}

void UPDRaidHUDViewModel::OnWorldChanged()
{
	HitFeedbackRemaining = 0.f;
	HitMarkerKind = EPDHitMarkerKind::Penetrated;
	DamageNumbers.Reset();
	CancelLists();
	Extractions.Reset();
	MemberOverrides.Reset();
	DepartedMembers.Reset();
	LastRaidMembers.Reset();
	SelectedExtraction = NAME_None;
	RaidEndServerTime = -1.;
	LastHeldItem.Reset();
	Notice = FText::GetEmpty();
	Refresh();
}

void UPDRaidHUDViewModel::NotifyConfirmedHit(const EPDHitMarkerKind Kind, const float Damage, const FVector WorldLocation, const bool bKilled,
	const bool bExplosion)
{
	HitMarkerKind = Kind;
	bLastConfirmedHitKilled = bKilled;
	bLastConfirmedHitExplosion = bExplosion;
	HitFeedbackRemaining = 0.f;
	// 피해 숫자는 옵션(기본 켜짐)을 따른다. 서버가 이 플레이어에게만 보낸 확정 피해라 동료의 숫자는 오지 않는다.
	const UPDGameUserSettings* Settings = UPDGameUserSettings::Get();
	if (Settings && Settings->IsDamageNumbersEnabled() && FMath::IsFinite(Damage) && Damage > 0.f)
	{
		if (DamageNumbers.Num() >= MaxDamageNumbers) DamageNumbers.RemoveAt(0);
		const float Duration=FMath::Max(UE_SMALL_NUMBER,DamageNumberDuration);
		DamageNumbers.Add({WorldLocation, Damage, Kind, Duration, Duration});
	}
	OnConfirmedHit.Broadcast();
}

void UPDRaidHUDViewModel::RefreshExtraction()
{
	const APlayerController* PC = GetOwningPlayerController();
	const UWorld* World = PC ? PC->GetWorld() : nullptr;
	const APDRaidGameState* Raid = World ? World->GetGameState<APDRaidGameState>() : nullptr;
	const FPDRaidParticipant* Self = Raid && PC->PlayerState ? Raid->FindRaidParticipant(PC->PlayerState) : nullptr;
	UE_MVVM_SET_PROPERTY_VALUE(bExtracting, Self && Self->State == EPDRaidParticipantState::Extracting && !Self->bLeaving);
	// 0초가 지나도 서버가 탈출을 확정하기 전까지는 대기 상태다. 화면은 0에서 멈추고 확정을 기다린다.
	ExtractionDuration = bExtracting ? Self->ExtractionDurationSeconds : 0.f;
	ExtractionRemaining = bExtracting ? FMath::Max(0.f, float(Self->ExtractionEndServerTime - Raid->GetServerWorldTimeSeconds())) : 0.f;
}

void UPDRaidHUDViewModel::RefreshBreath()
{
	const APlayerController* PC = GetOwningPlayerController();
	const auto* TPS = PC && !PC->IsInState(NAME_Spectating) ? Cast<ATPSCharacterBase>(PC->GetPawn()) : nullptr;
	const UPDFirstPersonAimComponent* Aim = TPS ? TPS->GetFirstPersonAimComponent() : nullptr;
	bShowBreath = Aim && Aim->CanHoldBreath();
	bHoldingBreath = bShowBreath && Aim->IsHoldingBreath();
	bBreathExhausted = bShowBreath && Aim->IsBreathExhausted();
	BreathLeft = Aim ? FMath::Clamp(Aim->GetBreathLeft(), 0.f, 1.f) : 1.f;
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
	bool bAction = AbilitySystem && AbilitySystem->GetTimedActionProgress(Remaining, Duration) && Duration > 0.f;

	// 소생받는 쪽은 소생하는 사람의 시간 행동을 받지 못하므로 체력 컴포넌트의 복제된 소생 시작 시각으로 계산한다.
	// 0초가 지나도 서버 확정 전이면 0초에서 기다리고, 소생이 끝나거나 끊기면 상태가 바뀌어 게이지가 사라진다.
	float ReviveRemaining = 0.f;
	float ReviveDuration = 0.f;
	bTimedActionIsBeingRevived = !bAction && Life && Life->GetReviveProgress(ReviveRemaining, ReviveDuration) && ReviveDuration > 0.f;
	if (bTimedActionIsBeingRevived)
	{
		bAction = true;
		Remaining = ReviveRemaining;
		Duration = ReviveDuration;
	}

	UE_MVVM_SET_PROPERTY_VALUE(bTimedAction, bAction);
	TimedActionRemaining = bTimedAction ? Remaining : 0.f;
	TimedActionDuration = bTimedAction ? Duration : 0.f;
	TimedActionLabel = FText::GetEmpty();
	bool bReceivedHealing = false;
	float ReceivedRemaining = 0.f, ReceivedDuration = 0.f;
	if (Life && Life->IsAlive() && AbilitySystem
		&& AbilitySystem->GetReceivedTimedActionProgress(ReceivedRemaining, ReceivedDuration, bReceivedHealing)
		&& (bReceivedHealing || !bAction))
	{
		UE_MVVM_SET_PROPERTY_VALUE(bTimedAction, true);
		TimedActionRemaining = ReceivedRemaining; TimedActionDuration = ReceivedDuration;
		TimedActionLabel = bReceivedHealing ? NSLOCTEXT("PADO.RaidHUD", "BeingHealed", "치료받는 중")
			: NSLOCTEXT("PADO.RaidHUD", "ReceivingAction", "도움받는 중");
		return;
	}
	if (bTimedActionIsBeingRevived)
	{
		TimedActionLabel = Text(TEXT("Gauge.BeingRevived"));
	}
	else if (bTimedAction)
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

void UPDRaidHUDViewModel::RefreshRevivePrompt()
{
 bShowRevivePrompt = false;
 ReviveTargetName = FText::GetEmpty();
 APlayerController* PC = GetOwningPlayerController();
 APDCharacterBase* Body = PC ? Cast<APDCharacterBase>(PC->GetPawn()) : nullptr;
 if (!Body || !Body->IsAlive()) return;
 const UPDUISubsystem* UI = GetOwningLocalPlayer() ? GetOwningLocalPlayer()->GetSubsystem<UPDUISubsystem>() : nullptr;
 if (UI && UI->IsWindowOpen()) return;
 const UPDInteractionComponent* Interaction = Body->GetInteractionComponent();
 AActor* Target = nullptr;
 UPrimitiveComponent* Aimed = nullptr;
 if (!Interaction || !Interaction->FindInteractionTarget(Target, Aimed)) return;
 const APDCharacterBase* Ally = Cast<APDCharacterBase>(Target);
 const UPDHealthComponent* AllyHealth = Ally ? Ally->GetHealthComponent() : nullptr;
 if (!AllyHealth || !AllyHealth->IsDowned() || AllyHealth->IsBeingRevived()) return;
 // FindInteractionTarget already invoked the target's CanInteract (range, wall, life and timed action).
 const APlayerState* PlayerState = Ally->GetPlayerState();
 ReviveTargetName = PlayerState ? FText::FromString(PlayerState->GetPlayerName()) : Text(TEXT("Member.Unknown"));
 ReviveInteractKey = FindActionKey(TSoftObjectPtr<UInputAction>(), TEXT("/Game/PADO/GASP/Input/IA_Interact.IA_Interact"), EKeys::E);
 bShowRevivePrompt = true;
}
