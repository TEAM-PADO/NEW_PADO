#include "PADO/Item/Component/PDHeldItemComponent.h"

#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "CollisionQueryParams.h"
#include "Components/SceneComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Character.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "Net/UnrealNetwork.h"
#include "PADO/AbilitySystem/Ability/PDGA_Base.h"
#include "PADO/AbilitySystem/Definition/PDFireActionDefinition.h"
#include "PADO/AbilitySystem/Definition/PDSingleActionDefinition.h"
#include "PADO/AbilitySystem/Tag/PDAbilityGameplayTags.h"
#include "PADO/AbilitySystem/Targeting/PDActionTargeting.h"
#include "PADO/Character/PDCharacterBase.h"
#include "PADO/Core/PDViewPoint.h"
#include "Core/Station/PDStationGameState.h"
#include "Inventory/Loot/PDLootContainerComponent.h"
#include "PADO/Inventory/PDItemExchangePolicy.h"
#include "PADO/Inventory/PDInventoryComponent.h"
#include "PADO/Item/Component/PDWeaponMagazineComponent.h"
#include "PADO/Item/Definition/PDItemDefinition.h"
#include "PADO/Item/Interface/PDReloadableItem.h"
#include "PADO/Item/PDWorldItemActor.h"
#include "PADO/Item/Trait/PDItemDrawTrait.h"
#include "PADO/Settings/PDGameplayRulesSettings.h"
#include "TimerManager.h"

DEFINE_LOG_CATEGORY_STATIC(LogPDHeldItemComponent, Log, All);

namespace
{
	constexpr float SpreadFractionPerShot = .25f;
	constexpr double SpreadRecoveryDelay = .15;
	constexpr double SpreadRecoveryDuration = .30;
}

UPDHeldItemComponent::UPDHeldItemComponent()
{
	SetIsReplicatedByDefault(true);
}

bool UPDHeldItemComponent::ConfigureAttachment(
	USceneComponent* NewAttachmentComponent,
	FName NewHandSocketName)
{
	if (IsValid(HeldItem) || !IsValid(NewAttachmentComponent) ||
		NewAttachmentComponent->GetOwner() != GetOwner() ||
		NewHandSocketName.IsNone() ||
		!NewAttachmentComponent->DoesSocketExist(NewHandSocketName))
	{
		return false;
	}

	RuntimeAttachmentComponent = NewAttachmentComponent;
	AttachmentComponent.OverrideComponent = NewAttachmentComponent;
	HandSocketName = NewHandSocketName;
	return true;
}

void UPDHeldItemComponent::TryDropHeldItem()
{
	AActor* Holder = GetOwner();
	if (!Holder || AreHandsBlocked())
	{
		return;
	}

	if (Holder->HasAuthority())
	{
		DropHeldItemUsingSettings(FVector::ZeroVector);
	}
	else
	{
		ServerDropHeldItem();
	}
}

bool UPDHeldItemComponent::DropHeldItemUsingSettings(
	FVector AdditionalImpulse)
{
	AActor* Holder = GetOwner();
	if (!Holder || !Holder->HasAuthority() || !HasHeldItem() ||
		!PDItemExchangePolicy::CanExchangeItems(Holder))
	{
		return false;
	}

	if (const auto* Station = GetWorld() ? GetWorld()->GetGameState<APDStationGameState>() : nullptr)
	{
		// A quickslot actor only represents an item which is still in carried storage.
		if (AreHandsBlocked() || HeldItem->IsQuickslotItem()) return false;
		const FPDItemInstance Item = HeldItem->GetItemInstance();
		auto* Inventory = UPDInventoryComponent::FindForPawn(Cast<APawn>(Holder));
		if (Inventory && HeldItem->IsEquippedBy(Inventory))
		{
			int32 Slot = INDEX_NONE;
			const auto* Stored = Inventory->GetEquipment().FindByInstanceId(Item.InstanceId, &Slot);
			if (!Stored) return false;
			FPDInventoryCommand Command;
			Command.Type = EPDInventoryCommandType::DropEquipment;
			Command.SourceSlot = Slot;
			Command.ExpectedSourceId = Stored->InstanceId;
			Command.ExpectedSourceQuantity = Stored->Quantity;
			return Inventory->ServerExecuteCommand(Command).Status == EPDInventoryCommandStatus::Applied;
		}
		if (Inventory && (Inventory->GetContainer().FindByInstanceId(Item.InstanceId) ||
			Inventory->GetEquipment().FindByInstanceId(Item.InstanceId) || Inventory->GetSafePocket().FindByInstanceId(Item.InstanceId) ||
			Inventory->GetStash().FindByInstanceId(Item.InstanceId))) return false;
		// BP-issued/AI held items may have no inventory entry. Reserve the destination
		// before destroying that actual item, without creating a world pickup.
		auto* Trash = Station->GetStationTrash();
		const auto* Catalog = Trash ? Trash->GetCatalog() : nullptr;
		if (!Catalog) return false;
		FPDItemContainer Plan = Trash->GetContainer();
		if (Plan.TryAddAll(Item, *Catalog) != EPDItemContainerResult::Success) return false;
		auto* DiscardedActor = HeldItem.Get();
		if (!ClearHeldItemForDestruction(DiscardedActor, [&] { Trash->ServerCommitContainer(MoveTemp(Plan)); })) return false;
		DiscardedActor->Destroy();
		if (auto* Pawn = Cast<APawn>(Holder)) Trash->ServerRevealItemKindFor(Pawn->GetPlayerState(), Item.ItemId);
		return true;
	}

	return DropHeldItem(
		MakeDropTransform(),
		Holder->GetActorForwardVector() * DropForwardImpulse +
			AdditionalImpulse);
}

bool UPDHeldItemComponent::TryPickUp(APDWorldItemActor* Item)
{
	AActor* Holder = GetOwner();
	if (!Holder || !Holder->HasAuthority() || !CanPickUpItem(Item))
	{
		return false;
	}

	const FName AttachSocket =
		ResolveHolderSocketName(Item->GetItemDefinition());
	USceneComponent* AttachComponent = ResolveAttachmentComponent(AttachSocket);
	if (!AttachComponent || !AttachComponent->DoesSocketExist(AttachSocket))
	{
		return false;
	}

	if (UPDInventoryComponent* Inventory = UPDInventoryComponent::FindForPawn(Cast<APawn>(Holder));
		Inventory && Inventory->GetOwner() == Holder && Item->GetItemDefinition() && Item->GetItemDefinition()->IsWeapon()
		&& !Item->IsEquippedBy(Inventory) && !Item->IsQuickslotItemOf(Inventory))
	{
		// 몸이 인벤토리를 직접 소유하면(AI) BP 지급도 장착칸에 기록한다.
		// PlayerState 소유 물품은 기존 상호작용·인벤토리가 거래를 시작하며, 손 자체의 보유 계약은 유지한다.
		bool bHeld = false;
		if (Inventory->ServerPickUpWorldItem(*Item, *this, bHeld) != EPDItemContainerResult::Success) return false;
		if (!bHeld) Item->Destroy();
		return bHeld;
	}

	if (!Item->EnterHeldState(Holder, AttachComponent, AttachSocket))
	{
		return false;
	}

	HeldItem = Item;
	BeginDraw(*Item);
	Holder->ForceNetUpdate();
	RefreshDrawPresentation();
	BroadcastHeldItemChanged();
	return true;
}

bool UPDHeldItemComponent::CanPickUpItem(const APDWorldItemActor* Item) const
{
	return GetOwner() &&
		!IsValid(HeldItem) &&
		IsValid(Item) &&
		Item->CanBePickedUp() &&
		!AreHandsBlocked();
}

bool UPDHeldItemComponent::DropHeldItem(
	const FTransform& DropTransform,
	FVector DropImpulse)
{
	AActor* Holder = GetOwner();
	if (!Holder || !Holder->HasAuthority() || !IsValid(HeldItem))
	{
		return false;
	}

	// 퀵슬롯 아이템은 인벤토리에 그대로 있고 손의 액터는 보여 주기용이다. 내려놓으면 아이템이
	// 하나 더 생기므로 내려놓지 않는다. 버리기는 인벤토리 화면에서 수량을 정해 한다.
	if (HeldItem->IsQuickslotItem())
	{
		return false;
	}

	if (!HeldItem->ExitHeldState(DropTransform, DropImpulse))
	{
		return false;
	}

	HeldItem = nullptr;
	Holder->ForceNetUpdate();
	RefreshDrawPresentation();
	BroadcastHeldItemChanged();
	return true;
}

bool UPDHeldItemComponent::DestroyHeldItem()
{
	APDWorldItemActor* Item = HeldItem;
	if (!ClearHeldItemForDestruction(Item))
	{
		return false;
	}

	Item->Destroy();
	return true;
}

bool UPDHeldItemComponent::InterruptPerRoundReload()
{
	UPDWeaponMagazineComponent* Magazine = IsValid(HeldItem) ? HeldItem->GetMagazineComponent() : nullptr;
	if (!Magazine || !Magazine->IsPerRoundReloading() || Magazine->GetCurrentMagazineAmmo() <= 0 || !GetOwner())
	{
		return false;
	}
	if (GetOwner()->HasAuthority())
	{
		return Magazine->CancelReload();
	}
	ServerInterruptPerRoundReload();
	return true;
}

void UPDHeldItemComponent::ServerInterruptPerRoundReload_Implementation()
{
	InterruptPerRoundReload();
}

bool UPDHeldItemComponent::PressHeldItemUse()
{
	// 한 발씩 장전 중 사격 입력은 장전을 멈춘다(넣은 탄은 남음). 멈춘 뒤 다음 입력부터 쏜다.
	if (InterruptPerRoundReload())
	{
		return false;
	}
	if (AreHandsBlocked() || InputPressedItem.IsValid() || !IsValid(HeldItem))
	{
		return false;
	}

	InputPressedItem = HeldItem;
	if (!SendShot(HeldItem))
	{
		InputPressedItem = nullptr;
		InputPressedAbilityHandle = FGameplayAbilitySpecHandle();
		return false;
	}

	// 자동 발사는 누르고 있는 동안 활성화를 다시 연다. 한 발이 한 활성화라서
	// 발사마다 예측 ID가 생기고 연출과 반동을 그 단위로 걸 수 있다.
	const float FireInterval = ResolveAutomaticFireInterval(HeldItem);
	if (UWorld* World = GetWorld(); World && FireInterval > 0.0f)
	{
		World->GetTimerManager().SetTimer(
			AutomaticFireTimerHandle,
			this,
			&UPDHeldItemComponent::HandleAutomaticFire,
			FireInterval,
			true);
	}

	return true;
}

bool UPDHeldItemComponent::ReleaseHeldItemUse()
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(AutomaticFireTimerHandle);
	}
	else
	{
		AutomaticFireTimerHandle.Invalidate();
	}

	APDWorldItemActor* PressedItem = InputPressedItem.Get();
	const FGameplayAbilitySpecHandle PressedHandle = InputPressedAbilityHandle;
	InputPressedItem = nullptr;
	InputPressedAbilityHandle = FGameplayAbilitySpecHandle();
	return IsValid(PressedItem) && PressedItem->ReleaseUse(PressedHandle);
}

void UPDHeldItemComponent::HandleAutomaticFire()
{
	APDWorldItemActor* PressedItem = InputPressedItem.Get();

	// 발사 중에 아이템을 놓거나 바꿨으면 멈춘다.
	if (AreHandsBlocked() || !IsValid(PressedItem) || PressedItem != HeldItem)
	{
		ReleaseHeldItemUse();
		return;
	}

	SendShot(PressedItem);
}

bool UPDHeldItemComponent::SendShot(APDWorldItemActor* Item)
{
	if (AreHandsBlocked() || !IsValid(Item) || !Item->PressUse(InputPressedAbilityHandle))
	{
		return false;
	}

	// 이 머신에서 실제로 활성화된 발이다. 서버가 나중에 거부할 수는 있지만,
	// 반동이 실제 발사보다 앞서 나가지는 않는다. Fire Action은 Press가 방아쇠를
	// 당긴 것일 뿐이라 발을 Action이 직접 알린다.
	if (DoesPressFireShot(Item))
	{
		NotifyLocalShotFired(Item);
	}
	return true;
}

bool UPDHeldItemComponent::DoesPressFireShot(const APDWorldItemActor* Item) const
{
	const UPDItemDefinition* Definition =
		IsValid(Item) ? Item->GetItemDefinition() : nullptr;
	const UPDAbilityDefinition* UseAction = Definition
		? Definition->UseAction.Get()
		: nullptr;
	const TSubclassOf<UPDGA_Base> AbilityClass = UseAction
		? UseAction->GetAbilityClass()
		: nullptr;
	const UPDGA_Base* AbilityCDO = AbilityClass
		? AbilityClass->GetDefaultObject<UPDGA_Base>()
		: nullptr;
	return !AbilityCDO || !AbilityCDO->UsesLocalTriggerInput();
}

void UPDHeldItemComponent::NotifyLocalShotFired(APDWorldItemActor* Item)
{
	RecordShotSpread(Item);
	OnLocalShotFired.Broadcast(Item);
}

const UPDFireActionDefinition* UPDHeldItemComponent::GetFirstShotAccuracyAction(const APDWorldItemActor* Item) const
{
	const APawn* Pawn = Cast<APawn>(GetOwner());
	const UPDItemDefinition* Definition = Item && Item == GetHeldItem() ? Item->GetItemDefinition() : nullptr;
	if (!Pawn || !Cast<APlayerController>(Pawn->GetController()) ||
		!Definition || !GetDefault<UPDGameplayRulesSettings>()->FirstShotAccuracyWeapons.Contains(Definition->ItemId))
	{
		return nullptr;
	}
	const auto* Fire = Cast<UPDFireActionDefinition>(Definition->UseAction);
	return Fire && Fire->PelletsPerShot == 1 ? Fire : nullptr;
}

float UPDHeldItemComponent::FAccumulatedSpread::GetFractionAt(double WorldTime) const
{
	const double RecoveryAlpha = FMath::Clamp((WorldTime - RecoveryStartTime) / SpreadRecoveryDuration, 0., 1.);
	return FractionAfterShot * static_cast<float>(1. - RecoveryAlpha);
}

float UPDHeldItemComponent::GetAccumulatedSpreadFraction(const APDWorldItemActor& Item) const
{
	const UWorld* World = GetWorld();
	const FAccumulatedSpread* Spread = SpreadByItem.Find(Item.GetItemInstanceId());
	return World && Spread ? Spread->GetFractionAt(World->GetTimeSeconds()) : 0.f;
}

void UPDHeldItemComponent::RecordShotSpread(const APDWorldItemActor* Item)
{
	const UWorld* World = GetWorld();
	const UPDFireActionDefinition* Fire = GetFirstShotAccuracyAction(Item);
	if (!World || !Fire || !Item->GetItemInstanceId().IsValid())
	{
		return;
	}

	const double Now = World->GetTimeSeconds();
	for (auto It = SpreadByItem.CreateIterator(); It; ++It)
	{
		if (It.Value().GetFractionAt(Now) <= 0.f)
		{
			It.RemoveCurrent();
		}
	}

	FAccumulatedSpread& Spread = SpreadByItem.FindOrAdd(Item->GetItemInstanceId());
	Spread.FractionAfterShot = FMath::Min(1.f, Spread.GetFractionAt(Now) + SpreadFractionPerShot);
	// 정상 연사 간격에는 회복이 시작되지 않게 한다.
	Spread.RecoveryStartTime = Now + FMath::Max(SpreadRecoveryDelay, static_cast<double>(Fire->ShotInterval) + .02);
}

float UPDHeldItemComponent::ResolveAutomaticFireInterval(
	const APDWorldItemActor* Item) const
{
	const UPDItemDefinition* Definition =
		IsValid(Item) ? Item->GetItemDefinition() : nullptr;
	const UPDSingleActionDefinition* SingleAction = Definition
		? Cast<UPDSingleActionDefinition>(Definition->UseAction)
		: nullptr;
	return SingleAction ? SingleAction->GetAutomaticFireInterval() : 0.0f;
}

bool UPDHeldItemComponent::TryReloadHeldItem()
{
	return TryReloadHeldItemWithAmmo(FGameplayTag());
}

bool UPDHeldItemComponent::TryReloadHeldItemWithAmmo(FGameplayTag AmmoItemId)
{
	AActor* Holder = GetOwner();
	if (!Holder || !HasHeldItem() || AreHandsBlocked() || !IsReadyToUse(HeldItem))
	{
		return false;
	}

	if (Holder->HasAuthority())
	{
		return ReloadHeldItemAuthority(AmmoItemId);
	}

	// 쏘던 중이면 이 순간 스스로 멈춘다. 서버는 이 요청보다 먼저 보낸 발을 먼저
	// 처리하고 재장전한다. 예측으로 봐도 안 되는 요청은 보내지 않는다.
	if (UPDWeaponMagazineComponent* Magazine = HeldItem->GetMagazineComponent())
	{
		if (!Magazine->CanRequestReload(AmmoItemId))
		{
			return false;
		}

		Magazine->MarkReloadRequested();
		ReloadRequestedItem = HeldItem;
	}

	ServerReloadHeldItem(AmmoItemId);
	return true;
}

bool UPDHeldItemComponent::CancelHeldItemReload()
{
	const AActor* Holder = GetOwner();
	APDWorldItemActor* Item = GetHeldItem();
	UPDWeaponMagazineComponent* Magazine =
		Item ? Item->GetMagazineComponent() : nullptr;
	return Holder && Holder->HasAuthority() && Magazine &&
		Magazine->CancelReload();
}

bool UPDHeldItemComponent::UseHeldItemWithTarget(AActor* TargetActor)
{
	return GetOwner() && GetOwner()->HasAuthority() &&
		IsValid(HeldItem) &&
		HeldItem->ActivateUseWithTarget(TargetActor);
}

bool UPDHeldItemComponent::TryUseHeldItemOnTeammate()
{
	const UPDActionTargeting* Targeting = ResolveTeammateTargeting();
	if (!GetOwner() || !Targeting || AreHandsBlocked())
	{
		return false;
	}

	AActor* Teammate = FindAimedTeammate(*Targeting);
	if (!Teammate)
	{
		return false;
	}

	if (GetOwner()->HasAuthority())
	{
		return UseHeldItemOnTeammateAuthority(Teammate);
	}

	ServerUseHeldItemOnTeammate(Teammate);
	return true;
}

bool UPDHeldItemComponent::IsUsableTeammate(const AActor* Candidate) const
{
	const APDCharacterBase* Character = Cast<APDCharacterBase>(Candidate);
	const APlayerState* PlayerState = Character ? Character->GetPlayerState() : nullptr;
	return Character && Character != GetOwner() && Character->IsAlive() &&
		PlayerState && !PlayerState->IsABot();
}

void UPDHeldItemComponent::ServerUseHeldItemOnTeammate_Implementation(AActor* Teammate)
{
	UseHeldItemOnTeammateAuthority(Teammate);
}

bool UPDHeldItemComponent::UseHeldItemOnTeammateAuthority(AActor* Teammate)
{
	// 거리와 대상 상태(체력 등)는 사용 행동이 시작할 때 다시 본다. 여기서는 동료인지만 본다.
	return GetOwner() && GetOwner()->HasAuthority() && !AreHandsBlocked() &&
		ResolveTeammateTargeting() && IsUsableTeammate(Teammate) &&
		UseHeldItemWithTarget(Teammate);
}

const UPDActionTargeting* UPDHeldItemComponent::ResolveTeammateTargeting() const
{
	const APDWorldItemActor* Item = GetHeldItem();
	const UPDItemDefinition* Definition = Item ? Item->GetItemDefinition() : nullptr;
	const UPDAbilityDefinition* UseAction = Definition ? Definition->UseAction.Get() : nullptr;
	const UPDActionTargeting* Targeting = UseAction ? UseAction->ActionTargeting.Get() : nullptr;
	return Targeting && Targeting->AcceptsActivationTarget() ? Targeting : nullptr;
}

AActor* UPDHeldItemComponent::FindAimedTeammate(const UPDActionTargeting& Targeting) const
{
	AActor* Owner = GetOwner();
	const UWorld* World = GetWorld();
	if (!Owner || !World)
	{
		return nullptr;
	}

	FVector ViewLocation;
	FRotator ViewRotation;
	PDViewPoint::GetActorViewPoint(*Owner, ViewLocation, ViewRotation);
	const FVector TraceEnd = ViewLocation + ViewRotation.Vector() * TeammateAimDistance;

	// 동료끼리 가려도 모두 모으도록 Pawn 객체를 전부 받는다. 벽 너머는 아래에서 거른다.
	FCollisionQueryParams QueryParams(TEXT("PDTeammateAim"), false, Owner);
	TArray<FHitResult> Hits;
	World->SweepMultiByObjectType(
		Hits,
		ViewLocation,
		TraceEnd,
		FQuat::Identity,
		FCollisionObjectQueryParams(ECC_Pawn),
		FCollisionShape::MakeSphere(TeammateAimRadius),
		QueryParams);

	AActor* Nearest = nullptr;
	float NearestDistance = TNumericLimits<float>::Max();
	for (const FHitResult& Hit : Hits)
	{
		AActor* Candidate = Hit.GetActor();
		if (!IsUsableTeammate(Candidate) || !Targeting.IsActivationTargetInRange(*Owner, *Candidate))
		{
			continue;
		}

		const float Distance = FVector::Dist(Owner->GetActorLocation(), Candidate->GetActorLocation());
		if (Distance >= NearestDistance)
		{
			continue;
		}

		FCollisionQueryParams SightParams(TEXT("PDTeammateSight"), false, Owner);
		SightParams.AddIgnoredActor(Candidate);
		if (World->LineTraceTestByChannel(ViewLocation, Candidate->GetActorLocation(), ECC_Visibility, SightParams))
		{
			continue;
		}

		Nearest = Candidate;
		NearestDistance = Distance;
	}
	return Nearest;
}

APDWorldItemActor* UPDHeldItemComponent::GetHeldItem() const
{
	// 파괴가 예약된 아이템이 GC 전까지 손에 남은 것처럼 보이지 않게 유효성까지 확인한다.
	return IsValid(HeldItem) ? HeldItem.Get() : nullptr;
}

bool UPDHeldItemComponent::HasHeldItem() const
{
	return GetHeldItem() != nullptr;
}

USceneComponent* UPDHeldItemComponent::GetAttachmentComponent() const
{
	return ResolveAttachmentComponent(HandSocketName);
}

FName UPDHeldItemComponent::GetHandSocketName() const
{
	return HandSocketName;
}

FName UPDHeldItemComponent::ResolveHolderSocketName(
	const UPDItemDefinition* ItemDefinition) const
{
	const FName SocketOverride = IsValid(ItemDefinition)
		? ItemDefinition->Presentation.HolderSocketNameOverride
		: NAME_None;
	return SocketOverride.IsNone() ? HandSocketName : SocketOverride;
}

USceneComponent* UPDHeldItemComponent::GetAttachmentComponentForItem(
	const UPDItemDefinition* ItemDefinition) const
{
	return ResolveAttachmentComponent(ResolveHolderSocketName(ItemDefinition));
}

void UPDHeldItemComponent::BeginPlay()
{
	Super::BeginPlay();

	RuntimeAttachmentComponent = ResolveAttachmentComponent(HandSocketName);
	if (!RuntimeAttachmentComponent || HandSocketName.IsNone() ||
		!RuntimeAttachmentComponent->DoesSocketExist(HandSocketName))
	{
		UE_LOG(
			LogPDHeldItemComponent,
			Warning,
			TEXT("Holder '%s'에서 Hand 소켓 '%s'를 제공하는 Attachment Component를 찾지 못했습니다."),
			*GetNameSafe(GetOwner()),
			*HandSocketName.ToString());
	}
}

void UPDHeldItemComponent::EndPlay(
	const EEndPlayReason::Type EndPlayReason)
{
	if (GetOwner() && GetOwner()->HasAuthority() && IsValid(HeldItem))
	{
		HeldItem->ExitHeldState(HeldItem->GetActorTransform(), FVector::ZeroVector);
		HeldItem = nullptr;
	}
	StopDrawPresentation();

	Super::EndPlay(EndPlayReason);
}

void UPDHeldItemComponent::GetLifetimeReplicatedProps(
	TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(UPDHeldItemComponent, HeldItem);
	DOREPLIFETIME(UPDHeldItemComponent, HeldItemDraw);
}

void UPDHeldItemComponent::OnRep_HeldItem()
{
	if (IsValid(HeldItem))
	{
		// RuntimeState와 HeldItem은 서로 다른 Actor/Component에서 복제되므로
		// 어느 쪽 RepNotify가 먼저 와도 클라이언트 부착을 다시 맞춘다.
		HeldItem->RefreshReplicatedAttachment();
	}
	RefreshDrawPresentation();
	BroadcastHeldItemChanged();
}

void UPDHeldItemComponent::OnRep_HeldItemDraw()
{
	// HeldItem과 같은 갱신으로 오므로 어느 RepNotify가 먼저 불려도 두 값은 이미 들어와 있다.
	RefreshDrawPresentation();
}

void UPDHeldItemComponent::ServerDropHeldItem_Implementation()
{
	if (!AreHandsBlocked())
	{
		DropHeldItemUsingSettings(FVector::ZeroVector);
	}
}

void UPDHeldItemComponent::ServerReloadHeldItem_Implementation(FGameplayTag AmmoItemId)
{
	if (AreHandsBlocked() || !ReloadHeldItemAuthority(AmmoItemId))
	{
		ClientRejectReload();
	}
}

void UPDHeldItemComponent::ClientRejectReload_Implementation()
{
	APDWorldItemActor* Item = ReloadRequestedItem.Get();
	ReloadRequestedItem = nullptr;
	if (UPDWeaponMagazineComponent* Magazine =
		IsValid(Item) ? Item->GetMagazineComponent() : nullptr)
	{
		Magazine->ClearReloadRequest();
	}
}

USceneComponent* UPDHeldItemComponent::ResolveAttachmentComponent(
	FName SocketName) const
{
	if (SocketName.IsNone())
	{
		return nullptr;
	}

	AActor* Holder = GetOwner();
	if (!Holder)
	{
		return nullptr;
	}

	// An explicit Body selection is authoritative. A missing socket must not
	// silently attach the weapon to the hidden mannequin or an equipment mesh.
	if (!AttachmentComponent.ComponentProperty.IsNone() || !AttachmentComponent.PathToComponent.IsEmpty() ||
		AttachmentComponent.OtherActor.IsValid() || AttachmentComponent.OverrideComponent.IsValid())
	{
		USceneComponent* ExplicitComponent = Cast<USceneComponent>(AttachmentComponent.GetComponent(Holder));
		return IsValid(ExplicitComponent) && ExplicitComponent->DoesSocketExist(SocketName) ? ExplicitComponent : nullptr;
	}

	if (IsValid(RuntimeAttachmentComponent) && RuntimeAttachmentComponent->DoesSocketExist(SocketName))
	{
		return RuntimeAttachmentComponent;
	}

	// 별도 Configure 호출 없이 컴포넌트만 붙여도 동작하도록, 같은 이름의
	// 소켓을 가진 SkeletalMesh를 우선 탐색한다.
	TInlineComponentArray<USkeletalMeshComponent*> SkeletalMeshes(Holder);
	for (USkeletalMeshComponent* SkeletalMesh : SkeletalMeshes)
	{
		if (IsValid(SkeletalMesh) && SkeletalMesh->DoesSocketExist(SocketName))
		{
			return SkeletalMesh;
		}
	}

	TInlineComponentArray<USceneComponent*> SceneComponents(Holder);
	for (USceneComponent* SceneComponent : SceneComponents)
	{
		if (IsValid(SceneComponent) &&
			SceneComponent->DoesSocketExist(SocketName))
		{
			return SceneComponent;
		}
	}

	return nullptr;
}

FTransform UPDHeldItemComponent::MakeDropTransform() const
{
	const AActor* Holder = GetOwner();
	if (!Holder)
	{
		return FTransform::Identity;
	}

	const FVector DropLocation = Holder->GetActorLocation() +
		Holder->GetActorForwardVector() * DropForwardDistance +
		FVector::UpVector * DropHeightOffset;
	return FTransform(Holder->GetActorRotation(), DropLocation);
}

bool UPDHeldItemComponent::ClearHeldItemForDestruction(
	APDWorldItemActor* Item, TFunction<void()> BeforeNotify)
{
	AActor* Holder = GetOwner();
	if (!Holder || !Holder->HasAuthority() || !IsValid(Item) ||
		HeldItem != Item)
	{
		return false;
	}

	if (InputPressedItem.Get() == Item)
	{
		InputPressedItem = nullptr;
		InputPressedAbilityHandle = FGameplayAbilitySpecHandle();
	}

	if (!Item->ExitHeldState(Item->GetActorTransform(), FVector::ZeroVector, true))
	{
		UE_LOG(
			LogPDHeldItemComponent,
			Warning,
			TEXT("파괴되는 Item '%s'의 Held 상태 정리에 실패했지만 Holder 참조는 제거합니다."),
			*GetNameSafe(Item));
	}

	HeldItem = nullptr;
	if (BeforeNotify) BeforeNotify();
	Holder->ForceNetUpdate();
	RefreshDrawPresentation();
	BroadcastHeldItemChanged();
	return true;
}

bool UPDHeldItemComponent::ReloadHeldItemAuthority(FGameplayTag AmmoItemId)
{
	AActor* Holder = GetOwner();
	APDWorldItemActor* Item = GetHeldItem();
	if (!Holder || !Holder->HasAuthority() || !Item || !IsReadyToUse(Item) ||
		!Item->GetClass()->ImplementsInterface(UPDReloadableItem::StaticClass()))
	{
		return false;
	}

	return IPDReloadableItem::Execute_TryStartReload(Item, Holder, AmmoItemId);
}

void UPDHeldItemComponent::BroadcastHeldItemChanged()
{
	OnHeldItemChanged.Broadcast(HeldItem);
}

bool UPDHeldItemComponent::AreHandsBlocked() const
{
	const UAbilitySystemComponent* AbilitySystem =
		UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(GetOwner());
	return AbilitySystem &&
		AbilitySystem->HasMatchingGameplayTag(TAG_PD_State_HandsBlocked);
}

bool UPDHeldItemComponent::IsReadyToUse(const APDWorldItemActor* Item) const
{
	// 손 아이템과 아이템 상태는 서로 다른 액터에서 복제된다. 둘 다 이 아이템을 든 것으로
	// 보여야 꺼내기 시각을 본다. 어느 한쪽이 늦으면 아직 준비 전이다.
	return Item && Item == GetHeldItem() &&
		Item->GetItemState() == EPDWorldItemState::Held &&
		GetServerWorldTime() >= HeldItemDraw.ReadyServerTime;
}

void UPDHeldItemComponent::BeginDraw(const APDWorldItemActor& Item)
{
	const UPDItemDefinition* Definition = Item.GetItemDefinition();
	const UPDItemDrawTrait* DrawTrait = Definition ? Definition->FindTrait<UPDItemDrawTrait>() : nullptr;
	HeldItemDraw.StartServerTime = GetServerWorldTime();
	HeldItemDraw.ReadyServerTime =
		HeldItemDraw.StartServerTime + (DrawTrait ? DrawTrait->GetReadyTime() : 0.0f);
}

void UPDHeldItemComponent::RefreshDrawPresentation()
{
	APDWorldItemActor* Item = GetHeldItem();
	if (Item == PresentedDrawItem.Get() &&
		(!Item || PresentedDrawStartServerTime == HeldItemDraw.StartServerTime))
	{
		return;
	}

	// 넣기 모션은 없다. 손 아이템이 바뀌면 이전 꺼내기를 끝내고 새 아이템의 꺼내기를 바로 재생한다.
	StopDrawPresentation();
	PresentedDrawItem = Item;
	PresentedDrawStartServerTime = HeldItemDraw.StartServerTime;

	const UPDItemDefinition* Definition = Item ? Item->GetItemDefinition() : nullptr;
	const UPDItemDrawTrait* DrawTrait = Definition ? Definition->FindTrait<UPDItemDrawTrait>() : nullptr;
	UAnimMontage* Montage = DrawTrait ? DrawTrait->DrawMontage.Get() : nullptr;
	UAnimInstance* AnimInstance = Montage ? ResolveHolderAnimInstance() : nullptr;

	// 데디케이티드 서버에는 보는 사람이 없다. 준비 시각은 재생과 상관없이 서버가 이미 정했다.
	if (!AnimInstance || IsNetMode(NM_DedicatedServer))
	{
		return;
	}

	// 늦게 받은 머신은 지난 만큼 건너뛰고, 이미 끝난 꺼내기는 재생하지 않는다.
	const float Position = FMath::Max(0.0f, GetServerWorldTime() - HeldItemDraw.StartServerTime);
	if (Position < Montage->GetPlayLength() &&
		AnimInstance->Montage_Play(Montage, 1.0f, EMontagePlayReturnType::MontageLength, Position) > 0.0f)
	{
		ActiveDrawMontage = Montage;
	}
}

void UPDHeldItemComponent::StopDrawPresentation()
{
	UAnimMontage* Montage = ActiveDrawMontage.Get();
	ActiveDrawMontage.Reset();
	UAnimInstance* AnimInstance = Montage ? ResolveHolderAnimInstance() : nullptr;
	if (AnimInstance && AnimInstance->Montage_IsPlaying(Montage))
	{
		AnimInstance->Montage_Stop(Montage->BlendOut.GetBlendTime(), Montage);
	}
}

UAnimInstance* UPDHeldItemComponent::ResolveHolderAnimInstance() const
{
	// 재장전·사용 몽타주와 같은 메시다. AnimBP가 도는 캐릭터 기본 메시다.
	const ACharacter* Character = Cast<ACharacter>(GetOwner());
	const USkeletalMeshComponent* Mesh = Character ? Character->GetMesh() : nullptr;
	return Mesh ? Mesh->GetAnimInstance() : nullptr;
}

float UPDHeldItemComponent::GetServerWorldTime() const
{
	const UWorld* World = GetWorld();
	if (!World)
	{
		return 0.0f;
	}

	const AGameStateBase* GameState = World->GetGameState();
	return GameState ? GameState->GetServerWorldTimeSeconds() : World->GetTimeSeconds();
}
