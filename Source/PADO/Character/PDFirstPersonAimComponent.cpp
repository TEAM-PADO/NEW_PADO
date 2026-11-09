#include "PADO/Character/PDFirstPersonAimComponent.h"

#include "Algo/AllOf.h"
#include "Animation/AnimSequenceBase.h"
#include "Camera/CameraTypes.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/AssetManager.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/StreamableManager.h"
#include "GameFramework/PlayerController.h"
#include "PADO/Character/PDFirstPersonAimAnimInstance.h"
#include "PADO/Item/Component/PDHeldItemComponent.h"
#include "PADO/Item/Definition/PDItemDefinition.h"
#include "PADO/Item/PDWorldItemActor.h"
#include "PADO/Item/Trait/PDItemFirstPersonAimTrait.h"
#include "TPSCharacterBase.h"

DEFINE_LOG_CATEGORY_STATIC(LogPDFirstPersonAim, Log, All);

namespace PDFirstPersonAim
{
	/** 전환 비율이 목표에 이만큼 가까우면 도착한 것으로 본다. */
	constexpr float BlendSettleTolerance = 0.001f;

	void PrepareDisplayOnly(UPrimitiveComponent& Component)
	{
		// 보이기만 한다. 총알·이동·카메라·상호작용 판정은 몸이 맡는다.
		Component.SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Component.SetGenerateOverlapEvents(false);
		Component.SetCanEverAffectNavigation(false);
		Component.CanCharacterStepUpOn = ECB_No;
		// 그림자는 가린 몸(World Space Representation)이 드리운다.
		Component.SetCastShadow(false);
	}

	void PrepareFirstPerson(UPrimitiveComponent& Component)
	{
		PrepareDisplayOnly(Component);
		Component.SetFirstPersonPrimitiveType(EFirstPersonPrimitiveType::FirstPerson);
		Component.SetOnlyOwnerSee(true);
		Component.SetVisibility(false);
	}
}

UPDFirstPersonAimComponent::UPDFirstPersonAimComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = true;
	SetIsReplicatedByDefault(false);
}

FTransform UPDFirstPersonAimComponent::MakeRigFromView(const FTransform& SightInRig, float SightDistance)
{
	// SightInView = SightInRig * RigFromView 가 시선 위 SightDistance 지점의 정면이 되게 한다.
	const FTransform DesiredSightInView(FQuat::Identity, FVector(SightDistance, 0.0, 0.0));
	return SightInRig.Inverse() * DesiredSightInView;
}

void UPDFirstPersonAimComponent::BeginPlay()
{
	Super::BeginPlay();

	// 캐릭터의 Tick이 조준 단계를 정한 뒤에 이번 프레임의 전환을 정한다.
	if (AActor* Owner = GetOwner())
	{
		AddTickPrerequisiteActor(Owner);
		if (UPDHeldItemComponent* HeldItems = Owner->FindComponentByClass<UPDHeldItemComponent>())
		{
			ShotFiredHandle = HeldItems->OnLocalShotFired.AddUObject(
				this,
				&UPDFirstPersonAimComponent::HandleLocalShotFired);
		}
	}
}

void UPDFirstPersonAimComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UPDHeldItemComponent* HeldItems =
			GetOwner() ? GetOwner()->FindComponentByClass<UPDHeldItemComponent>() : nullptr)
	{
		HeldItems->OnLocalShotFired.Remove(ShotFiredHandle);
	}
	ShotFiredHandle.Reset();
	ClearPresentation();
	ActiveItem.Reset();
	Super::EndPlay(EndPlayReason);
}

bool UPDFirstPersonAimComponent::IsLocalPlayerViewer() const
{
	const APawn* Pawn = Cast<APawn>(GetOwner());
	return Pawn && Pawn->IsLocallyControlled() && Cast<APlayerController>(Pawn->GetController()) != nullptr;
}

void UPDFirstPersonAimComponent::TickComponent(
	float DeltaTime,
	ELevelTick TickType,
	FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	ATPSCharacterBase* Character = Cast<ATPSCharacterBase>(GetOwner());
	const bool bLocalViewer = Character && IsLocalPlayerViewer();
	const UPDHeldItemComponent* HeldItems = bLocalViewer ? Character->GetHeldItemComponent() : nullptr;
	APDWorldItemActor* HeldItem = HeldItems ? HeldItems->GetHeldItem() : nullptr;
	if (HeldItem != ActiveItem.Get())
	{
		ResetForItem(HeldItem);
	}

	// 애셋을 다 불러오기 전에는 지금처럼 3인칭으로 조준한다.
	const bool bWantsFirstPerson =
		bLocalViewer && bPresentationReady && Character->GetAimState() == EPDAimState::Aiming;
	const float TargetAlpha = bWantsFirstPerson ? 1.0f : 0.0f;
	ViewBlendAlpha = TargetAlpha +
		(ViewBlendAlpha - TargetAlpha) * FMath::Exp(-FMath::Max(DeltaTime, 0.0f) * ViewBlendSpeed);
	if (FMath::Abs(ViewBlendAlpha - TargetAlpha) < PDFirstPersonAim::BlendSettleTolerance)
	{
		ViewBlendAlpha = TargetAlpha;
	}

	// 들어갈 때는 눈 가까이 와서 총과 몸을 함께 바꾼다. 나올 때는 총을 바로 숨기고,
	// 카메라가 머리 밖으로 나온 뒤 몸을 되돌린다.
	const bool bPastSwap = ViewBlendAlpha >= SwapAlpha && ViewBlendAlpha > 0.0f;
	SetGunShown(bWantsFirstPerson && bPastSwap);
	SetBodyHidden(bPastSwap && bPresentationReady);

	// 전환이 시작되면 리그를 미리 움직여 총이 나타나는 순간의 자세를 맞춰 둔다.
	if (RigComponent)
	{
		RigComponent->SetComponentTickEnabled(ViewBlendAlpha > 0.0f);
	}
	if (bLocalViewer)
	{
		UpdateEyeHeight(DeltaTime);
	}
}

void UPDFirstPersonAimComponent::ResetForItem(APDWorldItemActor* NewItem)
{
	ClearPresentation();
	ActiveItem = NewItem;

	const UPDItemDefinition* Definition = NewItem ? NewItem->GetItemDefinition() : nullptr;
	const UPDItemFirstPersonAimTrait* Trait =
		Definition ? Definition->FindTrait<UPDItemFirstPersonAimTrait>() : nullptr;
	if (!Trait)
	{
		return;
	}

	FString Error;
	if (!Trait->Validate(Error) || Trait->RigMesh.IsNull())
	{
		UE_LOG(LogPDFirstPersonAim, Warning, TEXT("'%s': 1인칭 조준 설정을 쓸 수 없습니다. %s"),
			*GetNameSafe(Definition), *Error);
		return;
	}
	if (!Definition->Presentation.SkeletalMesh)
	{
		UE_LOG(LogPDFirstPersonAim, Warning, TEXT("'%s': 1인칭 총은 Presentation의 스켈레탈 메시를 씁니다."),
			*GetNameSafe(Definition));
		return;
	}

	ActiveTrait = Trait;
	TArray<FSoftObjectPath> Paths;
	Trait->GatherAssetPaths(Paths);
	const bool bAllLoaded = Algo::AllOf(Paths, [](const FSoftObjectPath& Path)
	{
		return Path.ResolveObject() != nullptr;
	});
	if (bAllLoaded)
	{
		BuildPresentation();
		return;
	}

	LoadHandle = UAssetManager::GetStreamableManager().RequestAsyncLoad(
		Paths,
		FStreamableDelegate::CreateUObject(
			this,
			&UPDFirstPersonAimComponent::HandleAssetsLoaded,
			TWeakObjectPtr<APDWorldItemActor>(NewItem)));
}

void UPDFirstPersonAimComponent::HandleAssetsLoaded(TWeakObjectPtr<APDWorldItemActor> LoadedItem)
{
	// 불러오는 동안 다른 아이템으로 바꿨으면 버린다.
	if (LoadedItem.IsValid() && LoadedItem == ActiveItem && ActiveTrait && !bPresentationReady)
	{
		BuildPresentation();
	}
}

void UPDFirstPersonAimComponent::BuildPresentation()
{
	AActor* Owner = GetOwner();
	const APDWorldItemActor* Item = ActiveItem.Get();
	const UPDItemDefinition* Definition = Item ? Item->GetItemDefinition() : nullptr;
	const UPDItemFirstPersonAimTrait* Trait = ActiveTrait;
	USkeletalMesh* RigMesh = Trait ? Trait->RigMesh.Get() : nullptr;
	UAnimSequenceBase* Idle = Trait ? Trait->IdleAnimation.Get() : nullptr;
	if (!Owner || !Definition || !RigMesh || !Idle)
	{
		UE_LOG(LogPDFirstPersonAim, Warning, TEXT("'%s': 1인칭 조준 애셋을 불러오지 못했습니다."),
			*GetNameSafe(Definition));
		return;
	}

	// 팔 역할만 하는 리그다. 그리지 않지만 뼈는 매 프레임 계산해야 총이 따라간다.
	RigComponent = NewObject<USkeletalMeshComponent>(Owner, NAME_None, RF_Transient);
	RigComponent->SetSkeletalMeshAsset(RigMesh);
	RigComponent->SetAnimInstanceClass(UPDFirstPersonAimAnimInstance::StaticClass());
	RigComponent->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
	PDFirstPersonAim::PrepareDisplayOnly(*RigComponent);
	RigComponent->SetHiddenInGame(true);
	RigComponent->RegisterComponent();
	RigComponent->SetComponentTickEnabled(false);

	if (UPDFirstPersonAimAnimInstance* RigAnimation =
			Cast<UPDFirstPersonAimAnimInstance>(RigComponent->GetAnimInstance()))
	{
		RigAnimation->SetAnimations(Idle, Trait->MoveAnimation.Get(), Trait->FireAnimation.Get());
	}

	GunComponent = NewObject<USkeletalMeshComponent>(Owner, NAME_None, RF_Transient);
	GunComponent->SetSkeletalMeshAsset(Definition->Presentation.SkeletalMesh);
	GunComponent->SetAnimationMode(EAnimationMode::AnimationSingleNode);
	PDFirstPersonAim::PrepareFirstPerson(*GunComponent);
	GunComponent->RegisterComponent();
	GunComponent->AttachToComponent(
		RigComponent,
		FAttachmentTransformRules::SnapToTargetNotIncludingScale,
		Trait->RigWeaponSocketName);
	GunFireAnimation = Trait->GunFireAnimation.Get();

	for (const FPDFirstPersonAimPart& Part : Trait->Parts)
	{
		UStaticMesh* PartMesh = Part.Mesh.Get();
		if (!PartMesh)
		{
			continue;
		}
		UStaticMeshComponent* PartComponent = NewObject<UStaticMeshComponent>(Owner, NAME_None, RF_Transient);
		PartComponent->SetStaticMesh(PartMesh);
		PDFirstPersonAim::PrepareFirstPerson(*PartComponent);
		PartComponent->RegisterComponent();
		PartComponent->AttachToComponent(
			GunComponent,
			FAttachmentTransformRules::SnapToTargetNotIncludingScale,
			Part.SocketName);
		PartComponents.Add(PartComponent);
	}

	// 조준기를 맞출 소켓이 없으면 화면 중앙을 가리킬 수 없다. 3인칭 조준으로 남긴다.
	if (!GunComponent->DoesSocketExist(Trait->SightSocketName))
	{
		UE_LOG(LogPDFirstPersonAim, Warning, TEXT("'%s': 1인칭 총에 조준기 소켓 '%s'가 없어 3인칭으로 조준합니다."),
			*GetNameSafe(Definition), *Trait->SightSocketName.ToString());
		return;
	}
	if (!RigComponent->DoesSocketExist(Trait->RigWeaponSocketName))
	{
		UE_LOG(LogPDFirstPersonAim, Warning, TEXT("'%s': 리그에 총을 붙일 소켓 '%s'가 없습니다. 리그 원점에 붙입니다."),
			*GetNameSafe(Definition), *Trait->RigWeaponSocketName.ToString());
	}
	bPresentationReady = true;
}

void UPDFirstPersonAimComponent::ClearPresentation()
{
	SetGunShown(false);
	SetBodyHidden(false);
	ViewBlendAlpha = 0.0f;
	bPresentationReady = false;

	if (LoadHandle)
	{
		LoadHandle->CancelHandle();
		LoadHandle.Reset();
	}

	for (UStaticMeshComponent* Part : PartComponents)
	{
		if (Part)
		{
			Part->DestroyComponent();
		}
	}
	PartComponents.Reset();
	if (GunComponent)
	{
		GunComponent->DestroyComponent();
		GunComponent = nullptr;
	}
	if (RigComponent)
	{
		RigComponent->DestroyComponent();
		RigComponent = nullptr;
	}
	ActiveTrait = nullptr;
	GunFireAnimation = nullptr;
}

void UPDFirstPersonAimComponent::HandleLocalShotFired(APDWorldItemActor* Item)
{
	if (!bGunShown || Item != ActiveItem.Get())
	{
		return;
	}

	if (UPDFirstPersonAimAnimInstance* RigAnimation =
			RigComponent ? Cast<UPDFirstPersonAimAnimInstance>(RigComponent->GetAnimInstance()) : nullptr)
	{
		RigAnimation->PlayFire();
	}
	if (GunComponent && GunFireAnimation)
	{
		GunComponent->PlayAnimation(GunFireAnimation, false);
	}
}

void UPDFirstPersonAimComponent::SetGunShown(bool bShown)
{
	if (bGunShown == bShown)
	{
		return;
	}

	bGunShown = bShown;
	if (GunComponent)
	{
		GunComponent->SetVisibility(bShown);
	}
	for (UStaticMeshComponent* Part : PartComponents)
	{
		if (Part)
		{
			Part->SetVisibility(bShown);
		}
	}
	// 총이 나타나는 순간 조준기를 바로 화면 중앙에 둔다.
	bSightAligned = false;
}

void UPDFirstPersonAimComponent::SetBodyHidden(bool bHidden)
{
	if (bBodyHidden == bHidden)
	{
		return;
	}

	bBodyHidden = bHidden;
	if (!bHidden)
	{
		for (const TPair<TWeakObjectPtr<UPrimitiveComponent>, EFirstPersonPrimitiveType>& Entry : HiddenBodyPrimitives)
		{
			if (UPrimitiveComponent* Primitive = Entry.Key.Get())
			{
				Primitive->SetFirstPersonPrimitiveType(Entry.Value);
			}
		}
		HiddenBodyPrimitives.Reset();
		return;
	}

	// 몸·옷·장비와 손에 든 총처럼 캐릭터와 붙어 있는 것을 모두 가린다. 1인칭 컴포넌트는 뺀다.
	AActor* Owner = GetOwner();
	if (!Owner)
	{
		return;
	}
	TArray<AActor*> Actors;
	Owner->GetAttachedActors(Actors, true, true);
	Actors.Add(Owner);
	for (AActor* Actor : Actors)
	{
		TArray<UPrimitiveComponent*> Primitives;
		if (Actor)
		{
			Actor->GetComponents(Primitives);
		}
		for (UPrimitiveComponent* Primitive : Primitives)
		{
			if (!Primitive || Primitive == RigComponent || Primitive == GunComponent ||
				PartComponents.Contains(Primitive) ||
				Primitive->FirstPersonPrimitiveType == EFirstPersonPrimitiveType::FirstPerson)
			{
				continue;
			}
			HiddenBodyPrimitives.Emplace(Primitive, Primitive->FirstPersonPrimitiveType);
			Primitive->SetFirstPersonPrimitiveType(EFirstPersonPrimitiveType::WorldSpaceRepresentation);
		}
	}
}

void UPDFirstPersonAimComponent::UpdateEyeHeight(float DeltaSeconds)
{
	const ACharacter* Character = Cast<ACharacter>(GetOwner());
	const UCapsuleComponent* Capsule = Character ? Character->GetCapsuleComponent() : nullptr;
	if (!Capsule)
	{
		return;
	}

	// 발에서 잰 눈높이다. 앉으면 캡슐 중심이 바로 내려가므로 이 높이만 부드럽게 옮긴다.
	// 점프·계단처럼 발이 움직이는 것은 그대로 따른다.
	const float TargetHeight = Capsule->GetScaledCapsuleHalfHeight() + Character->BaseEyeHeight;
	EyeHeight = bEyeHeightValid
		? FMath::FInterpTo(EyeHeight, TargetHeight, DeltaSeconds, EyeHeightInterpSpeed)
		: TargetHeight;
	bEyeHeightValid = true;
}

FVector UPDFirstPersonAimComponent::GetEyeLocation() const
{
	const ACharacter* Character = Cast<ACharacter>(GetOwner());
	const UCapsuleComponent* Capsule = Character ? Character->GetCapsuleComponent() : nullptr;
	if (!Capsule)
	{
		return GetOwner() ? GetOwner()->GetActorLocation() : FVector::ZeroVector;
	}

	const FVector Feet = Capsule->GetComponentLocation() - FVector(0.0, 0.0, Capsule->GetScaledCapsuleHalfHeight());
	const float Height = bEyeHeightValid
		? EyeHeight
		: Capsule->GetScaledCapsuleHalfHeight() + Character->BaseEyeHeight;
	return Feet + FVector(0.0, 0.0, Height);
}

void UPDFirstPersonAimComponent::ApplyToView(float DeltaSeconds, FMinimalViewInfo& InOutView)
{
	if (ViewBlendAlpha <= 0.0f || !IsLocalPlayerViewer())
	{
		return;
	}

	InOutView.Location = FMath::Lerp(InOutView.Location, GetEyeLocation(), static_cast<double>(ViewBlendAlpha));
	if (!bGunShown)
	{
		return;
	}

	InOutView.bUseFirstPersonParameters = true;
	InOutView.FirstPersonFOV = FirstPersonFieldOfView > 0.0f ? FirstPersonFieldOfView : InOutView.FOV;
	InOutView.FirstPersonScale = FirstPersonScale;
	AlignRigToView(DeltaSeconds, InOutView);
}

void UPDFirstPersonAimComponent::AlignRigToView(float DeltaSeconds, const FMinimalViewInfo& View)
{
	const UPDItemFirstPersonAimTrait* Trait = ActiveTrait;
	if (!Trait || !RigComponent || !GunComponent)
	{
		return;
	}

	// 리그를 옮겨도 리그 기준 조준기 위치는 그대로다. 이번 프레임 자세의 값을 읽는다.
	const FTransform SightInRig = GunComponent->GetSocketTransform(Trait->SightSocketName, RTS_World)
		.GetRelativeTransform(RigComponent->GetComponentTransform());
	if (!bSightAligned)
	{
		SmoothedSightInRig = SightInRig;
		bSightAligned = true;
	}
	else
	{
		const float Alpha = 1.0f - FMath::Exp(-FMath::Max(DeltaSeconds, 0.0f) * SightAlignSpeed);
		SmoothedSightInRig.BlendWith(SightInRig, Alpha);
	}

	const FTransform ViewTransform(View.Rotation, View.Location);
	RigComponent->SetWorldTransform(MakeRigFromView(SmoothedSightInRig, Trait->SightDistance) * ViewTransform);
}
