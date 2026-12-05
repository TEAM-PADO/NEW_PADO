#include "PADO/Character/PDFirstPersonAimComponent.h"

#include "Algo/AllOf.h"
#include "Animation/AnimSequenceBase.h"
#include "Camera/CameraTypes.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/AssetManager.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Kismet/KismetRenderingLibrary.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "Particles/ParticleSystemComponent.h"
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
#include "TPSCharacterMovementComponent.h"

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
	// 들어갈 때만 무기별 속도(배율 조준경은 느리게), 풀 때는 플레이어 값.
	const float BlendSpeed = bWantsFirstPerson && ActiveTrait && ActiveTrait->AimViewBlendSpeed > 0.0f
		? ActiveTrait->AimViewBlendSpeed
		: ViewBlendSpeed;
	ViewBlendAlpha = TargetAlpha +
		(ViewBlendAlpha - TargetAlpha) * FMath::Exp(-FMath::Max(DeltaTime, 0.0f) * BlendSpeed);
	if (FMath::Abs(ViewBlendAlpha - TargetAlpha) < PDFirstPersonAim::BlendSettleTolerance)
	{
		ViewBlendAlpha = TargetAlpha;
	}

	// 들어갈 때는 눈 가까이 와서 총과 몸을 함께 바꾼다. 나올 때는 총을 바로 숨기고,
	// 카메라가 머리 밖으로 나온 뒤 몸을 되돌린다.
	const bool bPastSwap = ViewBlendAlpha >= SwapAlpha && ViewBlendAlpha > 0.0f;
	SetGunShown(bWantsFirstPerson && bPastSwap);
	if (bGunShown)
	{
		// 발사 큐가 3인칭 총구에 붙인 효과는 이번 프레임에 생길 수 있어 매 프레임 확인한다.
		HideThirdPersonEffectsForOwner();
	}
	SetBodyHidden(bPastSwap && bPresentationReady);

	// 전환이 시작되면 리그를 미리 움직여 총이 나타나는 순간의 자세를 맞춰 둔다.
	if (RigComponent)
	{
		RigComponent->SetComponentTickEnabled(ViewBlendAlpha > 0.0f);
	}
	if (bLocalViewer)
	{
		UpdateEyeHeight(DeltaTime);
		UpdateSway(*Character, DeltaTime);
	}
}

bool UPDFirstPersonAimComponent::CanHoldBreath() const
{
	// UpdateSway의 숨 참기 조건과 같다: 총이 보이고(정조준), 흔들림과 숨 참기 시간이 있는 조준경.
	return bGunShown && ActiveTrait && ActiveTrait->ScopeSwayAngle > 0.0f && ActiveTrait->HoldBreathSeconds > 0.0f;
}

bool UPDFirstPersonAimComponent::IsBreathExhausted() const
{
	return GetWorld() && GetWorld()->GetTimeSeconds() < ExhaustedUntil;
}

void UPDFirstPersonAimComponent::UpdateSway(ATPSCharacterBase& Character, float DeltaSeconds)
{
	APlayerController* Controller = Cast<APlayerController>(Character.GetController());
	const float Angle = bGunShown && ActiveTrait ? ActiveTrait->ScopeSwayAngle : 0.0f;
	const float HoldSeconds = ActiveTrait ? ActiveTrait->HoldBreathSeconds : 0.0f;
	const double Now = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
	const bool bExhausted = Now < ExhaustedUntil;
	// 정조준 §19 숨 참기: 정조준 중 달리기 키(Shift)를 누르고 있는 동안. 정조준 중에는 달리기가 되지 않으므로 겹치지 않는다.
	const UTPSCharacterMovementComponent* Movement = Character.GetTPSMovement();
	const bool bShiftHeld = Movement && Movement->IsSprintingRequested();
	bHoldingBreath = Angle > 0.0f && HoldSeconds > 0.0f && bShiftHeld && !bExhausted && BreathLeft > 0.0f;
	if (bHoldingBreath)
	{
		BreathLeft -= DeltaSeconds / HoldSeconds;
		if (BreathLeft <= 0.0f)
		{
			BreathLeft = 0.0f;
			bHoldingBreath = false;
			ExhaustedUntil = Now + ActiveTrait->ExhaustedSeconds;
		}
	}
	else if (!bExhausted && HoldSeconds > 0.0f)
	{
		BreathLeft = FMath::Min(1.0f, BreathLeft + DeltaSeconds / FMath::Max(ActiveTrait->BreathRecoverSeconds, 0.1f));
	}
	FRotator NewSway = FRotator::ZeroRotator;
	if (Controller && Angle > 0.0f)
	{
		SwayAngle = Angle;
		SwaySpeed = ActiveTrait->ScopeSwaySpeed;
		SwayTime += DeltaSeconds * SwaySpeed;
		const float Moving = Character.GetVelocity().Size2D() > 50.0f ? ActiveTrait->MovingSwayMultiplier : 1.0f;
		const float Breath = bHoldingBreath ? 0.0f : (bExhausted ? ActiveTrait->ExhaustedSwayMultiplier : 1.0f);
		// 들어 올리는 동안 0에서 커지고, 걷기 시작·멈춤·숨 참기도 부드럽게 바뀐다(숨을 참으면 빨리 멈춘다).
		SwayScale = FMath::FInterpTo(SwayScale, Moving * Breath * RaiseAlpha, DeltaSeconds, bHoldingBreath ? 8.0f : 4.0f);
		NewSway.Yaw = SwayAngle * SwayScale * FMath::Sin(SwayTime);
		NewSway.Pitch = SwayAngle * SwayScale * 0.5f * FMath::Sin(2.0f * SwayTime);
	}
	else if (Controller && SwayScale > 0.01f && SwayExitInterpSpeed > 0.0f)
	{
		// 정조준 §25: 조준경을 풀면 흔들림을 한 번에 빼지 않고 빠르게 줄여 화면이 튀지 않게 한다.
		SwayTime += DeltaSeconds * SwaySpeed;
		SwayScale = FMath::FInterpTo(SwayScale, 0.0f, DeltaSeconds, SwayExitInterpSpeed);
		NewSway.Yaw = SwayAngle * SwayScale * FMath::Sin(SwayTime);
		NewSway.Pitch = SwayAngle * SwayScale * 0.5f * FMath::Sin(2.0f * SwayTime);
	}
	else
	{
		SwayScale = 0.0f;
	}
	// 마우스·반동이 바꾼 회전은 그대로 두고 흔들림의 변화만 더한다(쌓이지 않음, 정조준을 풀면 더했던 만큼 되돌림).
	if (Controller && !NewSway.Equals(AppliedSway, 1.e-4f))
	{
		Controller->SetControlRotation(Controller->GetControlRotation() + (NewSway - AppliedSway));
	}
	AppliedSway = Controller ? NewSway : FRotator::ZeroRotator;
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

	// 정조준 §23: 리그는 숨긴 채, 리그 뼈를 그대로 따라가는 팔 메시(장갑·소매)만 보인다.
	for (const TSoftObjectPtr<USkeletalMesh>& VisualMesh : Trait->RigVisualMeshes)
	{
		USkeletalMesh* Mesh = VisualMesh.Get();
		if (!Mesh)
		{
			continue;
		}
		USkeletalMeshComponent* Arm = NewObject<USkeletalMeshComponent>(Owner, NAME_None, RF_Transient);
		Arm->SetSkeletalMeshAsset(Mesh);
		PDFirstPersonAim::PrepareFirstPerson(*Arm);
		Arm->RegisterComponent();
		Arm->AttachToComponent(RigComponent, FAttachmentTransformRules::SnapToTargetNotIncludingScale);
		Arm->SetLeaderPoseComponent(RigComponent);
		ArmComponents.Add(Arm);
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
	BuildScope();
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
	for (USkeletalMeshComponent* Arm : ArmComponents)
	{
		if (Arm)
		{
			Arm->DestroyComponent();
		}
	}
	ArmComponents.Reset();
	if (ScopeCapture)
	{
		ScopeCapture->DestroyComponent();
		ScopeCapture = nullptr;
	}
	ScopeLensComponent = nullptr;   // 부품 목록에 들어 있어 위에서 지웠다.
	ScopeTarget = nullptr;
	LensDynamic = nullptr;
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
	FireKick = 1.0f;   // 정조준 §20 D: AlignRigToView에서 되돌아온다
	// 1인칭 총구 화염: 3인칭 총구(숨은 몸 옆)가 아니라 화면 속 1인칭 총구에서 보이게 한다.
	if (UNiagaraSystem* Flash = ActiveTrait && GunComponent ? ActiveTrait->FirstPersonMuzzleFlash.Get() : nullptr)
	{
		const FName MuzzleSocket(TEXT("Muzzle"));
		if (UNiagaraComponent* FlashComponent = UNiagaraFunctionLibrary::SpawnSystemAttached(Flash, GunComponent, MuzzleSocket,
				FVector::ZeroVector, FRotator::ZeroRotator, EAttachLocation::SnapToTarget, true))
		{
			FlashComponent->SetFirstPersonPrimitiveType(EFirstPersonPrimitiveType::FirstPerson);
			FlashComponent->SetOnlyOwnerSee(true);
		}
		HideThirdPersonEffectsForOwner();
	}
}

bool UPDFirstPersonAimComponent::GetFirstPersonMuzzleLocation(FVector& OutLocation) const
{
	const FName MuzzleSocket(TEXT("Muzzle"));
	if (!bGunShown || !GunComponent || !GunComponent->DoesSocketExist(MuzzleSocket))
	{
		return false;
	}
	// 1인칭 총은 시점 쪽으로 FirstPersonScale만큼 줄여 그려지므로 화면에 보이는 자리도 그만큼 당긴다.
	const FVector Socket = GunComponent->GetSocketLocation(MuzzleSocket);
	OutLocation = LastViewLocation + (Socket - LastViewLocation) * FirstPersonScale;
	return true;
}

void UPDFirstPersonAimComponent::HideThirdPersonEffectsForOwner()
{
	// 1인칭 화면 동안 3인칭 총에 붙은 총구 효과(화염 등)는 사수 화면에서 숨긴다. 다른 플레이어에게는 그대로 보인다.
	const APDWorldItemActor* Item = ActiveItem.Get();
	const USceneComponent* ThirdPersonMesh = Item && ActiveTrait && !ActiveTrait->FirstPersonMuzzleFlash.IsNull() ? Item->GetItemMesh() : nullptr;
	if (!ThirdPersonMesh)
	{
		return;
	}
	for (USceneComponent* Child : ThirdPersonMesh->GetAttachChildren())
	{
		if (UFXSystemComponent* Effect = Cast<UFXSystemComponent>(Child); Effect && !Effect->bOwnerNoSee)
		{
			Effect->SetOwnerNoSee(true);
		}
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
	for (USkeletalMeshComponent* Arm : ArmComponents)
	{
		if (Arm)
		{
			Arm->SetVisibility(bShown);
		}
	}
	// 총이 나타나는 순간 조준기를 바로 화면 중앙에 둔다(들어 올리기 오프셋은 그 위에 따로 줄어든다).
	bSightAligned = false;
	RaiseElapsed = 0.0f;
	RaiseAlpha = bShown && RaiseDuration > 0.0f ? 0.0f : 1.0f;
	if (LensDynamic)
	{
		LensDynamic->SetScalarParameterValue(TEXT("Brightness"), bShown && (ScopeFadeInTime > 0.0f || ScopeFadeInDelay > 0.0f) ? 0.0f : LensBaseBrightness);
	}
	// 렌즈 속 확대는 1인칭 총이 보이는 동안만 그린다(화면을 한 번 더 그리는 비용).
	if (ScopeCapture)
	{
		ScopeCapture->bCaptureEveryFrame = bShown;
	}
}

void UPDFirstPersonAimComponent::BuildScope()
{
	const UPDItemFirstPersonAimTrait* Trait = ActiveTrait;
	UStaticMesh* LensMesh = Trait && Trait->ScopeMagnification > 0.0f ? Trait->ScopeLensMesh.Get() : nullptr;
	UMaterialInterface* LensMaterial = LensMesh ? Trait->ScopeLensMaterial.Get() : nullptr;
	AActor* Owner = GetOwner();
	if (!LensMesh || !LensMaterial || !GunComponent || !Owner || !GunComponent->DoesSocketExist(Trait->ScopeLensSocketName))
	{
		return;
	}

	// 톤매핑 전 장면 색(HDR)으로 받는다. 렌즈가 화면에서 다시 톤매핑되므로 최종 색을 받으면 두 번 보정돼 색이 진해진다.
	ScopeTarget = UKismetRenderingLibrary::CreateRenderTarget2D(this, Trait->ScopeTextureSize, Trait->ScopeTextureSize, RTF_RGBA16f);
	LensDynamic = UMaterialInstanceDynamic::Create(LensMaterial, this);
	LensDynamic->SetTextureParameterValue(TEXT("ScopeTexture"), ScopeTarget);
	LensBaseBrightness = 1.0f;
	LensDynamic->GetScalarParameterValue(FHashedMaterialParameterInfo(TEXT("Brightness")), LensBaseBrightness);

	ScopeLensComponent = NewObject<UStaticMeshComponent>(Owner, NAME_None, RF_Transient);
	ScopeLensComponent->SetStaticMesh(LensMesh);
	ScopeLensComponent->SetMaterial(0, LensDynamic);
	PDFirstPersonAim::PrepareFirstPerson(*ScopeLensComponent);
	ScopeLensComponent->RegisterComponent();
	ScopeLensComponent->AttachToComponent(GunComponent, FAttachmentTransformRules::SnapToTargetNotIncludingScale, Trait->ScopeLensSocketName);
	PartComponents.Add(ScopeLensComponent);

	// 시점(눈) 위치에서 시선 방향으로 찍는다. 붙이지 않고 매 프레임 시점에 맞춘다(UpdateScope).
	ScopeCapture = NewObject<USceneCaptureComponent2D>(Owner, NAME_None, RF_Transient);
	ScopeCapture->TextureTarget = ScopeTarget;
	ScopeCapture->CaptureSource = SCS_SceneColorHDRNoAlpha;
	ScopeCapture->bCaptureEveryFrame = false;
	ScopeCapture->bCaptureOnMovement = false;
	ScopeCapture->bAlwaysPersistRenderingState = true;
	ScopeCapture->HiddenActors.Add(Owner);
	// 1인칭 총·리그·부품도 확대 장면에서 뺀다(들어 올리는 중 렌즈에 총 자신이 비치지 않게).
	ScopeCapture->HideComponent(RigComponent);
	ScopeCapture->HideComponent(GunComponent);
	for (UStaticMeshComponent* Part : PartComponents)
	{
		ScopeCapture->HideComponent(Part);
	}
	for (USkeletalMeshComponent* Arm : ArmComponents)
	{
		ScopeCapture->HideComponent(Arm);
	}
	ScopeCapture->RegisterComponent();
}

void UPDFirstPersonAimComponent::UpdateScope(const FMinimalViewInfo& View)
{
	const UPDItemFirstPersonAimTrait* Trait = ActiveTrait;
	if (!ScopeCapture || !ScopeLensComponent || !Trait || Trait->ScopeMagnification <= 0.0f)
	{
		return;
	}
	ScopeCapture->SetWorldLocationAndRotation(View.Location, View.Rotation);

	// 렌즈가 화면에서 차지하는 각도를 배율로 나눈 화각으로 찍으면, 렌즈 속 장면이 배율만큼 커 보인다.
	// 1인칭 총은 FirstPersonFOV로 그려지므로 렌즈의 화면 크기도 그 비율만큼 커진다.
	const FBoxSphereBounds Bounds = ScopeLensComponent->Bounds;
	const float Distance = FMath::Max(static_cast<float>(FVector::Dist(View.Location, Bounds.Origin)), 1.0f);
	const float Radius = FMath::Max(static_cast<float>(FMath::Max(Bounds.BoxExtent.Y, Bounds.BoxExtent.Z)), 0.1f);
	const float ScreenScale = FMath::Tan(FMath::DegreesToRadians(View.FOV * 0.5f))
		/ FMath::Tan(FMath::DegreesToRadians(FMath::Max(View.FirstPersonFOV, 1.0f) * 0.5f));
	const float LensAngle = 2.0f * FMath::RadiansToDegrees(FMath::Atan(Radius / Distance * ScreenScale));
	ScopeCapture->FOVAngle = FMath::Clamp(LensAngle / Trait->ScopeMagnification, 0.5f, 90.0f);
	LookSensitivityScale = 1.0f / Trait->ScopeMagnification;

	// 정조준 §14: 렌즈 속 화면은 렌즈가 화면에서 차지하는 크기만큼만 찍는다(장면을 한 번 더 그리는 비용이 픽셀 수에 비례).
	// 렌즈 크기가 변하는 들어 올리기 중에는 바꾸지 않고, 15% 넘게 달라질 때만 다시 만든다(창 크기·화각 변경).
	const APawn* OwnerPawn = Cast<APawn>(GetOwner());
	const APlayerController* Controller = OwnerPawn ? Cast<APlayerController>(OwnerPawn->GetController()) : nullptr;
	int32 ViewportX = 0;
	int32 ViewportY = 0;
	if (Controller)
	{
		Controller->GetViewportSize(ViewportX, ViewportY);
	}
	if (ScopeTarget && RaiseAlpha >= 1.0f && ViewportX > 0 && View.FOV > 1.0f)
	{
		const float Diameter = ViewportX * FMath::Tan(FMath::DegreesToRadians(LensAngle * 0.5f))
			/ FMath::Tan(FMath::DegreesToRadians(View.FOV * 0.5f));
		const int32 MaxSize = FMath::Max(Trait->ScopeTextureSize, 256);
		const int32 Wanted = FMath::Clamp(FMath::RoundToInt(Diameter * ScopeResolutionScale / 64.0f) * 64, 256, MaxSize);
		const int32 Current = ScopeTarget->SizeX;
		if (FMath::Abs(Wanted - Current) > Current * 0.15f)
		{
			UKismetRenderingLibrary::ResizeRenderTarget2D(ScopeTarget, Wanted, Wanted);
			UE_LOG(LogPDFirstPersonAim, Verbose, TEXT("Scope capture %d -> %d px (lens %.0f px on a %d px wide view)"), Current, Wanted, Diameter, ViewportX);
		}
	}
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
				PartComponents.Contains(Primitive) || ArmComponents.Contains(Primitive) ||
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

	LastViewLocation = InOutView.Location;
	InOutView.bUseFirstPersonParameters = true;
	UpdateRaise(DeltaSeconds);
	const float WeaponFirstPersonFOV = ActiveTrait ? ActiveTrait->FirstPersonFieldOfViewOverride : 0.0f;
	const float TargetFirstPersonFOV = WeaponFirstPersonFOV > 0.0f ? WeaponFirstPersonFOV
		: (FirstPersonFieldOfView > 0.0f ? FirstPersonFieldOfView : InOutView.FOV);
	// 총이 올라오는 동안 화면 화각에서 무기 화각으로 함께 옮겨 조준경이 갑자기 커지지 않게 한다.
	InOutView.FirstPersonFOV = FMath::Lerp(InOutView.FOV, TargetFirstPersonFOV, RaiseAlpha);
	InOutView.FirstPersonScale = FirstPersonScale;
	if (bDisableDepthOfFieldWhileAiming && RaiseAlpha >= DepthOfFieldOffRaiseAlpha)
	{
		// 시점 후처리는 맵 후처리 볼륨 위에 덮인다. 초점 거리 0 = 피사계 심도 끔(조준경 렌즈가 눈앞이라 흐려지던 것).
		InOutView.PostProcessSettings.bOverride_DepthOfFieldFocalDistance = true;
		InOutView.PostProcessSettings.DepthOfFieldFocalDistance = 0.0f;
		InOutView.PostProcessBlendWeight = 1.0f;
	}
	AlignRigToView(DeltaSeconds, InOutView);

	// 배율 조준경: 몸을 가린 뒤 남은 전환 동안 화면 화각을 무기 값으로 줄인다. 1인칭 총은 위에서 정한 화각 그대로다.
	LookSensitivityScale = 1.0f;
	const float AimFieldOfView = ActiveTrait ? ActiveTrait->AimFieldOfView : 0.0f;
	if (AimFieldOfView > 0.0f && InOutView.FOV > AimFieldOfView)
	{
		const float ZoomAlpha = FMath::Clamp((ViewBlendAlpha - SwapAlpha) / FMath::Max(1.0f - SwapAlpha, UE_SMALL_NUMBER), 0.0f, 1.0f);
		const float BaseFieldOfView = InOutView.FOV;
		InOutView.FOV = FMath::Lerp(BaseFieldOfView, AimFieldOfView, ZoomAlpha);
		LookSensitivityScale = FMath::Tan(FMath::DegreesToRadians(InOutView.FOV * 0.5f))
			/ FMath::Tan(FMath::DegreesToRadians(BaseFieldOfView * 0.5f));
	}
	UpdateScope(InOutView);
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
	// 들어 올리기: 내린 자세 오프셋(시선 기준)을 RaiseAlpha에 맞춰 0까지 줄인다.
	const float Lowered = 1.0f - RaiseAlpha;
	const FTransform RaiseOffset = Lowered > 0.0f
		? FTransform((RaiseRotationOffset * Lowered).Quaternion(), RaiseLocationOffset * Lowered)
		: FTransform::Identity;
	// 정조준 §20 D: 쏜 순간 총을 뒤로 밀고 총구를 들었다가 되돌린다(화면 속 총만, 조준 방향·탄착은 그대로).
	FireKick = FMath::FInterpTo(FireKick, 0.0f, DeltaSeconds, FMath::Max(Trait->FireKickRecoverSpeed, 0.1f));
	const FTransform KickOffset = FireKick > KINDA_SMALL_NUMBER
		? FTransform(FRotator(Trait->FireKickPitch * FireKick, 0.0f, 0.0f).Quaternion(), FVector(-Trait->FireKickBack * FireKick, 0.0, 0.0))
		: FTransform::Identity;
	RigComponent->SetWorldTransform(MakeRigFromView(SmoothedSightInRig, Trait->SightDistance) * KickOffset * RaiseOffset * ViewTransform);
}

void UPDFirstPersonAimComponent::UpdateRaise(float DeltaSeconds)
{
	RaiseElapsed += FMath::Max(DeltaSeconds, 0.0f);
	const float Linear = RaiseDuration > 0.0f ? FMath::Clamp(RaiseElapsed / RaiseDuration, 0.0f, 1.0f) : 1.0f;
	RaiseAlpha = 1.0f - FMath::Cube(1.0f - Linear);   // 끝에서 감속
	if (LensDynamic)
	{
		const float FadeTime = RaiseElapsed - ScopeFadeInDelay;
		const float Fade = ScopeFadeInTime > 0.0f ? FMath::Clamp(FadeTime / ScopeFadeInTime, 0.0f, 1.0f) : (FadeTime >= 0.0f ? 1.0f : 0.0f);
		LensDynamic->SetScalarParameterValue(TEXT("Brightness"), LensBaseBrightness * Fade);
	}
}
