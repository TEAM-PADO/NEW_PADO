#include "PADO/Item/Component/PDWeaponMagazineComponent.h"
#include "PADO/AbilitySystem/Rules/PDUserValueRules.h"
#include "PADO/AbilitySystem/Tag/PDAbilityGameplayTags.h"

#include "AbilitySystemGlobals.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimSequenceBase.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/Actor.h"
#include "GameFramework/GameStateBase.h"
#include "Net/UnrealNetwork.h"
#include "PADO/AbilitySystem/Component/PDAbilitySystemComponent.h"
#include "PADO/Inventory/PDInventoryComponent.h"
#include "PADO/Item/Catalog/PDItemCatalog.h"
#include "PADO/Item/Catalog/PDItemCatalogSubsystem.h"
#include "PADO/Item/PDWorldItemActor.h"
#include "PADO/Item/Definition/PDItemDefinition.h"
#include "PADO/Item/Trait/PDItemMagazineTrait.h"
#include "PADO/Item/Trait/PDItemAmmoTrait.h"

UPDWeaponMagazineComponent::UPDWeaponMagazineComponent()
{
	SetIsReplicatedByDefault(true);
}

const UPDItemAmmoTrait* UPDWeaponMagazineComponent::ResolveLoadedAmmoTrait() const
{
	const UPDItemMagazineTrait* MagazineTrait = ResolveMagazineTrait();
	if (!MagazineTrait || !LoadedAmmoItemId.IsValid())
	{
		return nullptr;
	}

	const UPDInventoryComponent* Inventory = ResolveHolderInventory();
	const UPDItemCatalog* Catalog = Inventory
		? Inventory->GetCatalog()
		: UPDItemCatalogSubsystem::GetCatalog(this);
	if (!Catalog || !Catalog->IsAmmoFor(LoadedAmmoItemId, *MagazineTrait))
	{
		return nullptr;
	}

	const UPDItemDefinition* Ammo = Catalog->FindDefinition(LoadedAmmoItemId);
	return Ammo ? Ammo->FindTrait<UPDItemAmmoTrait>() : nullptr;
}

float UPDWeaponMagazineComponent::GetLoadedAmmoDamageMultiplier() const
{
	const UPDItemAmmoTrait* AmmoTrait = ResolveLoadedAmmoTrait();
	return AmmoTrait && FMath::IsFinite(AmmoTrait->DamageMultiplier) && AmmoTrait->DamageMultiplier > 0.0f
		? AmmoTrait->DamageMultiplier
		: 1.0f;
}

int32 UPDWeaponMagazineComponent::GetLoadedAmmoPenetration() const
{
	const UPDItemAmmoTrait* AmmoTrait = ResolveLoadedAmmoTrait();
	return AmmoTrait ? FMath::Max(0, AmmoTrait->Penetration) : 0;
}

bool UPDWeaponMagazineComponent::InitializeMagazine(bool bResetToFull)
{
	return SetUpMagazine(bResetToFull, {}, FGameplayTag());
}

bool UPDWeaponMagazineComponent::InitializeMagazineWithAmmo(int32 LoadedAmmo, FGameplayTag LoadedAmmoItemIdToSet)
{
	return SetUpMagazine(true, LoadedAmmo, LoadedAmmoItemIdToSet);
}

bool UPDWeaponMagazineComponent::SetUpMagazine(
	bool bResetToFull,
	TOptional<int32> LoadedAmmo,
	FGameplayTag LoadedKind)
{
	AActor* Owner = GetOwner();
	const APDWorldItemActor* Item = Cast<APDWorldItemActor>(Owner);
	const UPDItemDefinition* Definition = Item ? Item->GetItemDefinition() : nullptr;
	if (!Owner || !Owner->HasAuthority() || !Definition)
	{
		return false;
	}
	const UPDItemMagazineTrait* MagazineTrait =
		Definition->FindTrait<UPDItemMagazineTrait>();
	if (LoadedAmmo.IsSet() &&
		(LoadedAmmo.GetValue() < 0 ||
			LoadedAmmo.GetValue() > (MagazineTrait ? MagazineTrait->Capacity : 0) ||
			(LoadedKind.IsValid() && !(MagazineTrait && MagazineTrait->UsesInventoryAmmo()))))
	{
		return false;
	}
	if (!MagazineTrait)
	{
		CancelReload();
		CurrentMagazineAmmo = 0;
		LoadedAmmoItemId = FGameplayTag();
		bMagazineInitialized = false;
		InitializedDefinition.Reset();
		BroadcastMagazineChanged();
		ForceOwnerNetUpdate();
		return true;
	}

	const bool bDefinitionChanged =
		InitializedDefinition.Get() != Definition;
	if (LoadedAmmo.IsSet())
	{
		CancelReload();
		CurrentMagazineAmmo = LoadedAmmo.GetValue();
		LoadedAmmoItemId = LoadedKind;
	}
	else if (bResetToFull || !bMagazineInitialized || bDefinitionChanged)
	{
		// 처음부터 가득 찬 탄창이다. 들어 있는 탄종은 정의가 정한다.
		CancelReload();
		CurrentMagazineAmmo = MagazineTrait->Capacity;
		LoadedAmmoItemId = MagazineTrait->StartingAmmoItemId;
	}
	else
	{
		CurrentMagazineAmmo = FMath::Clamp(
			CurrentMagazineAmmo,
			0,
			MagazineTrait->Capacity);
	}

	bMagazineInitialized = true;
	InitializedDefinition = Definition;
	BroadcastMagazineChanged();
	ForceOwnerNetUpdate();
	return true;
}

bool UPDWeaponMagazineComponent::CanConsumeRoundWithReplicatedState() const
{
	// bMagazineInitialized는 서버 전용 플래그다. 클라이언트는 Trait 존재와
	// 복제된 탄약·재장전 상태로 같은 결론에 도달한다.
	const AActor* Owner = GetOwner();
	const bool bInitialized =
		Owner && Owner->HasAuthority() ? bMagazineInitialized : true;
	return bInitialized && ResolveMagazineTrait() != nullptr && !bIsReloading &&
		!bReloadRequested && GetCurrentMagazineAmmo() > 0;
}

int32 UPDWeaponMagazineComponent::GetCurrentMagazineAmmo() const
{
	return FMath::Max(0, CurrentMagazineAmmo - GetUnprocessedLocalShotCount());
}

void UPDWeaponMagazineComponent::BeginLocalShotSession(
	FGameplayAbilitySpecHandle AbilityHandle,
	int32 LastShotIndex)
{
	const AActor* Owner = GetOwner();
	if (!Owner || Owner->HasAuthority())
	{
		return;
	}

	LocalShot.AbilityHandle = AbilityHandle;
	LocalShot.ShotIndex = FMath::Max(0, LastShotIndex);
	BroadcastMagazineChanged();
}

void UPDWeaponMagazineComponent::EndLocalShotSession(
	FGameplayAbilitySpecHandle AbilityHandle)
{
	if (LocalShot.AbilityHandle != AbilityHandle)
	{
		return;
	}

	// 무기를 놓은 뒤 서버는 남은 발을 버린다. 그 발을 계속 빼고 보여 주면
	// 다시 주웠을 때 탄약이 모자란 것으로 보인다.
	LocalShot = FPDMagazineShotMarkStruct();
	BroadcastMagazineChanged();
}

void UPDWeaponMagazineComponent::RecordLocalShot(
	FGameplayAbilitySpecHandle AbilityHandle,
	int32 ShotIndex)
{
	const AActor* Owner = GetOwner();
	if (!Owner || Owner->HasAuthority())
	{
		return;
	}

	LocalShot.AbilityHandle = AbilityHandle;
	LocalShot.ShotIndex = ShotIndex;
	BroadcastMagazineChanged();
}

void UPDWeaponMagazineComponent::RecordProcessedShot(
	FGameplayAbilitySpecHandle AbilityHandle,
	int32 ShotIndex)
{
	const AActor* Owner = GetOwner();
	if (!Owner || !Owner->HasAuthority())
	{
		return;
	}

	ProcessedShot.AbilityHandle = AbilityHandle;
	ProcessedShot.ShotIndex = ShotIndex;
}

int32 UPDWeaponMagazineComponent::GetUnprocessedLocalShotCount() const
{
	const AActor* Owner = GetOwner();
	if (!Owner || Owner->HasAuthority() || !LocalShot.AbilityHandle.IsValid())
	{
		return 0;
	}

	// 처리 기록이 다른 Spec 것이면 이번 Spec의 발은 아직 하나도 처리되지 않았다.
	const int32 ProcessedIndex =
		ProcessedShot.AbilityHandle == LocalShot.AbilityHandle
			? ProcessedShot.ShotIndex
			: 0;
	return FMath::Max(0, LocalShot.ShotIndex - ProcessedIndex);
}

bool UPDWeaponMagazineComponent::CanRequestReload(FGameplayTag RequestedAmmoItemId) const
{
	FGameplayTag Target;
	if (bReloadRequested || !ResolveReloadTarget(RequestedAmmoItemId, GetCurrentMagazineAmmo(), Target))
	{
		return false;
	}

	// 재장전 중에는 다른 탄종으로 바꾸는 요청만 보낸다. 같은 탄종인지는 서버가 본다.
	return !bIsReloading || RequestedAmmoItemId.IsValid();
}

void UPDWeaponMagazineComponent::MarkReloadRequested()
{
	bReloadRequested = true;
}

void UPDWeaponMagazineComponent::ClearReloadRequest()
{
	bReloadRequested = false;
}

void UPDWeaponMagazineComponent::ResolveReloadRequest()
{
	// 몽타주가 없는 재장전은 재장전 상태 없이 탄창만 바뀐다. 인벤토리 탄이 모자라 덜 찰 수
	// 있으므로 답 카운터로 판단한다. 몽타주 재장전은 OnRep_ReloadState가, 거부는 Held Item
	// Component가 푼다.
	if (bIsReloading || ObservedReloadAnswerCounter != ReloadAnswerCounter)
	{
		ObservedReloadAnswerCounter = ReloadAnswerCounter;
		ClearReloadRequest();
	}
}

bool UPDWeaponMagazineComponent::CanConsumeRound(FString& OutError) const
{
	OutError.Reset();
	const AActor* Owner = GetOwner();
	if (!Owner || !Owner->HasAuthority())
	{
		OutError = TEXT("탄약은 서버에서만 소비할 수 있습니다.");
		return false;
	}

	if (!bMagazineInitialized || !ResolveMagazineTrait())
	{
		OutError = TEXT("Item Magazine이 유효한 Definition으로 초기화되지 않았습니다.");
		return false;
	}

	if (bIsReloading)
	{
		OutError = TEXT("재장전 중에는 발사할 수 없습니다.");
		return false;
	}

	if (CurrentMagazineAmmo <= 0)
	{
		OutError = TEXT("탄창이 비어 있습니다.");
		return false;
	}

	return true;
}

bool UPDWeaponMagazineComponent::TryConsumeRound()
{
	FString Error;
	if (!CanConsumeRound(Error))
	{
		return false;
	}

	--CurrentMagazineAmmo;
	BroadcastMagazineChanged();
	ForceOwnerNetUpdate();
	return true;
}

bool UPDWeaponMagazineComponent::TryStartReload()
{
	return TryStartReloadWithAmmo(FGameplayTag());
}

bool UPDWeaponMagazineComponent::TryStartReloadWithAmmo(FGameplayTag RequestedAmmoItemId)
{
	AActor* Owner = GetOwner();
	const APDWorldItemActor* Item = Cast<APDWorldItemActor>(Owner);
	const UPDItemMagazineTrait* MagazineTrait = ResolveMagazineTrait();
	UWorld* World = GetWorld();
	FGameplayTag Target;
	if (!Owner || !Owner->HasAuthority() || !Item || !MagazineTrait || !World ||
		!bMagazineInitialized ||
		Item->GetItemState() != EPDWorldItemState::Held ||
		!ResolveReloadTarget(RequestedAmmoItemId, CurrentMagazineAmmo, Target))
	{
		return false;
	}

	if (bIsReloading)
	{
		// 재장전 중 다른 탄종을 고르면 기존 재장전을 취소하고 처음부터 다시 한다.
		if (!RequestedAmmoItemId.IsValid() || Target == PendingReloadAmmoItemId)
		{
			return false;
		}
		CancelReload();
	}

	// 회복품 사용 같은 다른 시간 행동이 진행 중이면 시작하지 않는다. 자기 재장전을
	// 다시 시작하는 경우는 위에서 이미 취소해 상태를 뗐다.
	UPDAbilitySystemComponent* HolderAbilitySystem = ResolveHolderAbilitySystem();
	if (HolderAbilitySystem && HolderAbilitySystem->IsTimedActionActive())
	{
		return false;
	}

	// 몽타주를 안 넣었으면 대기 없이 바로 채운다. 애니메이션이 아직 없는
	// 무기도 재장전은 되게 해 둔다.
	if (!MagazineTrait->ReloadMontage)
	{
		FillMagazine(Target);
		++ReloadAnswerCounter;
		BroadcastMagazineChanged();
		ForceOwnerNetUpdate();
		return true;
	}

	const float ReloadDuration = ResolveReloadDuration(*MagazineTrait);
	PendingReloadAmmoItemId = Target;
	bReloadFromEmpty = CurrentMagazineAmmo <= 0;
	bIsReloading = true;
	ReloadEndServerTime = GetSynchronizedWorldTime() + ReloadDuration;
	if (!PlayReloadMontage())
	{
		// Holder가 몽타주를 재생할 수 없으면 재장전을 시작하지 않는다.
		// 노티파이가 안 오므로 상태만 켜두면 영원히 끝나지 않는다.
		bIsReloading = false;
		ReloadEndServerTime = 0.0f;
		return false;
	}

	// 시간 행동 상태다. 충전 시각까지 붙어 다른 시간 행동을 막고 진행 막대에 보인다.
	if (HolderAbilitySystem)
	{
		ReloadTimedStateHandle = HolderAbilitySystem->BeginTimedActionState(ReloadDuration);
	}

	BroadcastReloadStateChanged();
	ForceOwnerNetUpdate();
	return true;
}

bool UPDWeaponMagazineComponent::NotifyReloadComplete()
{
	const AActor* Owner = GetOwner();
	if (!Owner || !Owner->HasAuthority() || !bIsReloading)
	{
		return false;
	}

	CompleteReload();
	return true;
}

bool UPDWeaponMagazineComponent::CancelReload()
{
	StopReloadMontage();
	EndReloadTimedState();

	if (!bIsReloading && ReloadEndServerTime <= 0.0f)
	{
		return false;
	}

	bIsReloading = false;
	ReloadEndServerTime = 0.0f;
	++ReloadCancelCounter;
	ObservedReloadCancelCounter = ReloadCancelCounter;
	BroadcastReloadStateChanged();
	ForceOwnerNetUpdate();
	return true;
}

int32 UPDWeaponMagazineComponent::GetMagazineCapacity() const
{
	const UPDItemMagazineTrait* MagazineTrait = ResolveMagazineTrait();
	return MagazineTrait ? MagazineTrait->Capacity : 0;
}

float UPDWeaponMagazineComponent::GetReloadRemainingTime() const
{
	return bIsReloading
		? FMath::Max(0.0f, ReloadEndServerTime - GetSynchronizedWorldTime())
		: 0.0f;
}

void UPDWeaponMagazineComponent::EndPlay(
	const EEndPlayReason::Type EndPlayReason)
{
	CancelReload();
	Super::EndPlay(EndPlayReason);
}

void UPDWeaponMagazineComponent::GetLifetimeReplicatedProps(
	TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME_CONDITION(
		UPDWeaponMagazineComponent,
		CurrentMagazineAmmo,
		COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(
		UPDWeaponMagazineComponent,
		LoadedAmmoItemId,
		COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(
		UPDWeaponMagazineComponent,
		ReloadAnswerCounter,
		COND_OwnerOnly);
	DOREPLIFETIME(UPDWeaponMagazineComponent, bIsReloading);
	DOREPLIFETIME(UPDWeaponMagazineComponent, bReloadFromEmpty);
	DOREPLIFETIME(UPDWeaponMagazineComponent, ReloadEndServerTime);
	DOREPLIFETIME(UPDWeaponMagazineComponent, ReloadCancelCounter);
	DOREPLIFETIME_CONDITION(
		UPDWeaponMagazineComponent,
		ProcessedShot,
		COND_OwnerOnly);
}

void UPDWeaponMagazineComponent::OnRep_CurrentMagazineAmmo()
{
	ResolveReloadRequest();
	BroadcastMagazineChanged();
}

void UPDWeaponMagazineComponent::OnRep_ProcessedShot()
{
	ResolveReloadRequest();
	BroadcastMagazineChanged();
}

void UPDWeaponMagazineComponent::OnRep_ReloadAnswer()
{
	ResolveReloadRequest();
}

void UPDWeaponMagazineComponent::OnRep_ReloadState()
{
	// 탄약은 서버가 정하고, 클라이언트는 같은 몽타주를 연출로만 맞춘다.
	// 완료는 몽타주를 끝까지 두고, 취소일 때만 끊는다.
	if (ObservedReloadCancelCounter != ReloadCancelCounter)
	{
		ObservedReloadCancelCounter = ReloadCancelCounter;
		StopReloadMontage();
	}
	else if (bIsReloading)
	{
		// bIsReloading와 ReloadEndServerTime이 같은 갱신에 오면 OnRep이 두 번 온다. 이미 재생 중인 장전을 다시 시작하면
		// 앞 재생이 '끊긴 종료'가 되어 OnReloadMontageEnded가 총 동작까지 처음 자세로 되돌린다(2인 확인 2026-12-01).
		const UAnimInstance* AnimInstance = ResolveHolderAnimInstance();
		UAnimMontage* Active = ActiveReloadMontage.Get();
		if (!Active || !AnimInstance || !AnimInstance->Montage_IsPlaying(Active))
		{
			PlayReloadMontage();
		}
	}

	// 서버가 재장전을 시작했거나, 시작한 뒤 바로 취소했다. 어느 쪽이든 요청에 대한
	// 답이다. 요청은 재장전 중이 아닐 때만 보내므로 이전 재장전의 소식일 수 없다.
	ClearReloadRequest();
	BroadcastReloadStateChanged();
}

void UPDWeaponMagazineComponent::OnReloadMontageEnded(
	UAnimMontage* Montage,
	bool bInterrupted)
{
	if (ActiveReloadMontage.Get() != Montage)
	{
		return;
	}

	ActiveReloadMontage.Reset();
	if (bInterrupted)
	{
		StopReloadMontage();   // 총 동작도 되돌린다(몽타주는 이미 끊김)
	}
	else
	{
		ActiveReloadItemMesh.Reset();   // 끝까지 갔다: 총 동작은 남은 프레임까지 두고 다시 건드리지 않는다
	}

	const AActor* Owner = GetOwner();
	if (!Owner || !Owner->HasAuthority() || !bIsReloading)
	{
		return;
	}

	if (bInterrupted)
	{
		// 무기 교체나 피격으로 끊겼으면 채우지 않는다.
		CancelReload();
		return;
	}

	// 노티파이를 아직 안 찍은 몽타주는 끝까지 재생된 시점에 채운다.
	CompleteReload();
}

const UPDItemMagazineTrait*
UPDWeaponMagazineComponent::ResolveMagazineTrait() const
{
	const APDWorldItemActor* Item = Cast<APDWorldItemActor>(GetOwner());
	const UPDItemDefinition* Definition = Item ? Item->GetItemDefinition() : nullptr;
	return Definition ? Definition->FindTrait<UPDItemMagazineTrait>() : nullptr;
}

float UPDWeaponMagazineComponent::GetSynchronizedWorldTime() const
{
	const UWorld* World = GetWorld();
	if (!World)
	{
		return 0.0f;
	}

	const AGameStateBase* GameState = World->GetGameState();
	return GameState
		? GameState->GetServerWorldTimeSeconds()
		: World->GetTimeSeconds();
}

UAnimInstance* UPDWeaponMagazineComponent::ResolveHolderAnimInstance() const
{
	const APDWorldItemActor* Item = Cast<APDWorldItemActor>(GetOwner());
	const ACharacter* Holder =
		Item ? Cast<ACharacter>(Item->GetHolder()) : nullptr;
	const USkeletalMeshComponent* Mesh = Holder ? Holder->GetMesh() : nullptr;
	return Mesh ? Mesh->GetAnimInstance() : nullptr;
}

bool UPDWeaponMagazineComponent::PlayReloadMontage()
{
	const UPDItemMagazineTrait* MagazineTrait = ResolveMagazineTrait();
	UAnimMontage* Montage = MagazineTrait ? MagazineTrait->ReloadMontage : nullptr;
	UAnimInstance* AnimInstance = ResolveHolderAnimInstance();
	if (!Montage || !AnimInstance)
	{
		return false;
	}

	// 재장전 시간 연구로 짧아진 만큼 빨리 재생해 충전 알림이 줄어든 시각에 오게 한다.
	const float CompleteTime = MagazineTrait->GetReloadCompleteTime();
	const float PlayRate = CompleteTime > 0.0f
		? CompleteTime / ResolveReloadDuration(*MagazineTrait)
		: MagazineTrait->ReloadSpeed;
	if (AnimInstance->Montage_Play(Montage, PlayRate) <= 0.0f)
	{
		return false;
	}

	ActiveReloadMontage = Montage;

	// 총 자체 장전 동작(§12 1-B): 손 몽타주와 같은 시각에 시작해 같은 시간 동안 재생한다. 보는 사람이 없는 서버는 건너뛴다.
	// 빈 탄창에서 시작한 재장전은 노리쇠·슬라이드까지 당기는 동작을 따로 쓸 수 있다(정조준 §20 C).
	UAnimSequenceBase* ItemAnimation = bReloadFromEmpty && MagazineTrait->ReloadItemAnimationEmpty
		? MagazineTrait->ReloadItemAnimationEmpty.Get() : MagazineTrait->ReloadItemAnimation.Get();
	if (const APDWorldItemActor* Item = Cast<APDWorldItemActor>(GetOwner()); Item && ItemAnimation
		&& GetWorld() && GetWorld()->GetNetMode() != NM_DedicatedServer)
	{
		if (USkeletalMeshComponent* ItemMesh = Cast<USkeletalMeshComponent>(Item->GetItemMesh()))
		{
			const float ItemLength = ItemAnimation->GetPlayLength();
			const float ReloadDuration = ResolveReloadDuration(*MagazineTrait);
			const float ItemRate = MagazineTrait->bFitReloadItemAnimationToReload && ReloadDuration > UE_KINDA_SMALL_NUMBER
				? ItemLength / ReloadDuration : PlayRate;
			ItemMesh->PlayAnimation(ItemAnimation, false);
			ItemMesh->SetPlayRate(FMath::Max(ItemRate, 0.01f));
			ActiveReloadItemMesh = ItemMesh;
		}
	}

	FOnMontageEnded EndDelegate;
	EndDelegate.BindUObject(
		this,
		&UPDWeaponMagazineComponent::OnReloadMontageEnded);
	AnimInstance->Montage_SetEndDelegate(EndDelegate, Montage);
	return true;
}

void UPDWeaponMagazineComponent::StopReloadMontage()
{
	// 끊긴 장전: 총 동작도 첫 자세(장전 전)로 되돌려 멈춘다. 끝까지 간 장전은 마지막 자세가 원래 자세다.
	if (USkeletalMeshComponent* ItemMesh = ActiveReloadItemMesh.Get())
	{
		ItemMesh->SetPosition(0.0f, false);
		ItemMesh->Stop();
	}
	ActiveReloadItemMesh.Reset();

	UAnimMontage* Montage = ActiveReloadMontage.Get();
	ActiveReloadMontage.Reset();
	if (!Montage)
	{
		return;
	}

	if (UAnimInstance* AnimInstance = ResolveHolderAnimInstance())
	{
		if (AnimInstance->Montage_IsPlaying(Montage))
		{
			AnimInstance->Montage_Stop(Montage->BlendOut.GetBlendTime(), Montage);
		}
	}
}

void UPDWeaponMagazineComponent::CompleteReload()
{
	AActor* Owner = GetOwner();
	const APDWorldItemActor* Item = Cast<APDWorldItemActor>(Owner);
	const UPDItemMagazineTrait* MagazineTrait = ResolveMagazineTrait();
	if (!Owner || !Owner->HasAuthority() || !Item || !MagazineTrait ||
		Item->GetItemState() != EPDWorldItemState::Held)
	{
		CancelReload();
		return;
	}

	bIsReloading = false;
	ReloadEndServerTime = 0.0f;
	EndReloadTimedState();
	FillMagazine(PendingReloadAmmoItemId);
	PendingReloadAmmoItemId = FGameplayTag();
	BroadcastMagazineChanged();
	BroadcastReloadStateChanged();
	ForceOwnerNetUpdate();
}

UPDAbilitySystemComponent* UPDWeaponMagazineComponent::ResolveHolderAbilitySystem() const
{
	const APDWorldItemActor* Item = Cast<APDWorldItemActor>(GetOwner());
	return Cast<UPDAbilitySystemComponent>(
		UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Item ? Item->GetHolder() : nullptr));
}

void UPDWeaponMagazineComponent::EndReloadTimedState()
{
	if (!ReloadTimedStateHandle.IsValid())
	{
		return;
	}

	// 손에서 떨어진 뒤에 끝나도 상태를 붙인 ASC에서 뗀다.
	if (UAbilitySystemComponent* AbilitySystem = ReloadTimedStateHandle.GetOwningAbilitySystemComponent())
	{
		AbilitySystem->RemoveActiveGameplayEffect(ReloadTimedStateHandle);
	}
	ReloadTimedStateHandle.Invalidate();
}

UPDInventoryComponent* UPDWeaponMagazineComponent::ResolveHolderInventory() const
{
	const APDWorldItemActor* Item = Cast<APDWorldItemActor>(GetOwner());
	return Item ? UPDInventoryComponent::FindForPawn(Cast<APawn>(Item->GetHolder())) : nullptr;
}

bool UPDWeaponMagazineComponent::ResolveReloadTarget(
	FGameplayTag RequestedAmmoItemId,
	int32 Ammo,
	FGameplayTag& OutTargetAmmoItemId) const
{
	OutTargetAmmoItemId = FGameplayTag();
	const UPDItemMagazineTrait* MagazineTrait = ResolveMagazineTrait();
	if (!MagazineTrait)
	{
		return false;
	}

	const UPDInventoryComponent* Inventory =
		MagazineTrait->UsesInventoryAmmo() ? ResolveHolderInventory() : nullptr;
	if (!Inventory)
	{
		// 인벤토리 탄을 쓰지 않으면 지금 탄종(없으면 시작 탄종)으로 가득 채운다. 탄종 교체는 없다.
		OutTargetAmmoItemId = LoadedAmmoItemId.IsValid() ? LoadedAmmoItemId : MagazineTrait->StartingAmmoItemId;
		return !RequestedAmmoItemId.IsValid() && Ammo < MagazineTrait->Capacity;
	}

	OutTargetAmmoItemId = Inventory->ResolveReloadAmmo(*MagazineTrait, Ammo, LoadedAmmoItemId, RequestedAmmoItemId);
	return OutTargetAmmoItemId.IsValid();
}

void UPDWeaponMagazineComponent::FillMagazine(FGameplayTag TargetAmmoItemId)
{
	const UPDItemMagazineTrait* MagazineTrait = ResolveMagazineTrait();
	if (!MagazineTrait)
	{
		return;
	}

	UPDInventoryComponent* Inventory = MagazineTrait->UsesInventoryAmmo() ? ResolveHolderInventory() : nullptr;
	if (!Inventory)
	{
		CurrentMagazineAmmo = MagazineTrait->Capacity;
		LoadedAmmoItemId = TargetAmmoItemId;
		return;
	}

	// 인벤토리 탄은 완료 시점에만 정산한다. 그사이 탄이 줄었으면 있는 만큼 넣는다.
	int32 SettledAmmo = CurrentMagazineAmmo;
	FGameplayTag SettledKind = LoadedAmmoItemId;
	if (Inventory->ServerSettleReload(
		*MagazineTrait,
		CurrentMagazineAmmo,
		LoadedAmmoItemId,
		TargetAmmoItemId,
		SettledAmmo,
		SettledKind))
	{
		CurrentMagazineAmmo = SettledAmmo;
		LoadedAmmoItemId = SettledKind;
	}
}

void UPDWeaponMagazineComponent::BroadcastMagazineChanged()
{
	OnMagazineChanged.Broadcast(GetCurrentMagazineAmmo(), GetMagazineCapacity());
}

void UPDWeaponMagazineComponent::BroadcastReloadStateChanged()
{
	OnReloadStateChanged.Broadcast(bIsReloading, ReloadEndServerTime);
}

void UPDWeaponMagazineComponent::ForceOwnerNetUpdate() const
{
	if (AActor* Owner = GetOwner())
	{
		Owner->ForceNetUpdate();
	}
}

float UPDWeaponMagazineComponent::ResolveReloadDuration(const UPDItemMagazineTrait& MagazineTrait) const
{
	// 0 이하 시간은 몽타주 배속을 낼 수 없으므로 아주 짧은 시간으로 둔다. 하한 값은 규칙 에셋이 정한다.
	return FMath::Max(UE_KINDA_SMALL_NUMBER, UPDUserValueRules::Resolve(TAG_PD_Value_ReloadTime,
		MagazineTrait.GetReloadCompleteTime() / MagazineTrait.ReloadSpeed, GetOwner(), ResolveHolderAbilitySystem()));
}
