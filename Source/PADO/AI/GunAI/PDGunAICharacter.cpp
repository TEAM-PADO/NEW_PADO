#include "PDGunAICharacter.h"

#include "PDAIVolleyAttackAbility.h"
#include "PDSearchLightComponent.h"
#include "PADO/AI/Components/PDAIWeaponControlComponent.h"
#include "PADO/AI/RangedEnemy/Equipment/PDAIEquipmentComponent.h"
#include "PADO/AbilitySystem/Attribute/PDHealthAttributeSet.h"
#include "PADO/AbilitySystem/Attribute/PDCombatAttributeSet.h"
#include "PADO/AbilitySystem/Component/PDAbilitySystemComponent.h"
#include "PADO/Character/PDHealthComponent.h"
#include "PADO/Core/PDCollisionChannels.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/SphereComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/CollisionProfile.h"
#include "GameFramework/Controller.h"
#include "Kismet/GameplayStatics.h"
#include "NiagaraFunctionLibrary.h"
#include "Net/UnrealNetwork.h"

APDGunAICharacter::APDGunAICharacter(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	PrimaryActorTick.bCanEverTick = true;
	AIEquipment = CreateDefaultSubobject<UPDAIEquipmentComponent>(TEXT("AIEquipment"));
	WeaponControl = CreateDefaultSubobject<UPDAIWeaponControlComponent>(TEXT("WeaponControl"));
	AttackAbilityClass = UPDAIVolleyAttackAbility::StaticClass();
	AutoPossessAI = EAutoPossessAI::PlacedInWorldOrSpawned;
	// 시야 소켓이 없으면 캡슐 중심에서 본다.
	BaseEyeHeight = 0.0f;

	// 총알만 받는 보조 히트박스. 캡슐 중심에 두고 크기·위치는 BP에서 맞춘다.
	HitAssist = CreateDefaultSubobject<USphereComponent>(TEXT("HitAssist"));
	HitAssist->SetupAttachment(GetCapsuleComponent());
	HitAssist->InitSphereRadius(40.0f);
	HitAssist->SetCollisionProfileName(UCollisionProfile::CustomCollisionProfileName);
	HitAssist->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	HitAssist->SetCollisionObjectType(ECC_Pawn);
	HitAssist->SetCollisionResponseToAllChannels(ECR_Ignore);
	HitAssist->SetCollisionResponseToChannel(PDCollisionChannel::Weapon, ECR_Block);
	HitAssist->SetGenerateOverlapEvents(false);
	HitAssist->SetCanEverAffectNavigation(false);
	HitAssist->CanCharacterStepUpOn = ECB_No;

	SearchLight = CreateDefaultSubobject<UPDSearchLightComponent>(TEXT("SearchLight"));
	SearchLight->SetupAttachment(GetMesh());
	SearchBeam = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("SearchBeam"));
	SearchBeam->SetupAttachment(SearchLight);
	SearchBeam->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	SearchBeam->SetGenerateOverlapEvents(false);
	SearchBeam->SetCastShadow(false);
	SearchBeam->SetCanEverAffectNavigation(false);
	SearchBeam->bReceivesDecals = false;
	SearchBeam->CanCharacterStepUpOn = ECB_No;
	SearchBeam->SetRelativeTransform(UPDSearchLightComponent::ComputeBeamTransform(
		SearchLight->OuterConeAngle, SearchLight->BeamLength, SearchLight->BeamWidthScale));
}

FRotator APDGunAICharacter::GetLookRotation() const
{
	if (const AController* OwnController = GetController()) return OwnController->GetControlRotation();
	return GetBaseAimRotation();
}

void APDGunAICharacter::GetActorEyesViewPoint(FVector& OutLocation, FRotator& OutRotation) const
{
	Super::GetActorEyesViewPoint(OutLocation, OutRotation);
	OutRotation = GetLookRotation();
	const USkeletalMeshComponent* Body = GetMesh();
	if (!EyeSocketName.IsNone() && Body && Body->DoesSocketExist(EyeSocketName))
	{
		OutLocation = Body->GetSocketLocation(EyeSocketName);
	}
}

void APDGunAICharacter::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(APDGunAICharacter, bWeaponDeployed);
}

void APDGunAICharacter::SetWeaponDeployed(const bool bDeployed)
{
	if (!HasAuthority() || bWeaponDeployed == bDeployed) return;
	bWeaponDeployed = bDeployed;
	ForceNetUpdate();
}

void APDGunAICharacter::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	// BP 뷰포트에서 길이·폭·원뿔 각도를 바꾸면 바로 보이게 한다.
	SearchLight->UpdateBeamShape();
}

void APDGunAICharacter::PostInitializeComponents()
{
	Super::PostInitializeComponents();
	// 탐조등은 시야와 같은 자리에서 나온다. 소켓은 BP 기본값이라 생성자가 아니라 여기서 붙인다.
	if (USkeletalMeshComponent* Body = GetMesh(); Body && !EyeSocketName.IsNone() && Body->DoesSocketExist(EyeSocketName))
	{
		SearchLight->AttachToComponent(Body, FAttachmentTransformRules::SnapToTargetNotIncludingScale, EyeSocketName);
	}
	SearchLight->InitializeSearchLight();
}

void APDGunAICharacter::UpdateSearchLight(const float DeltaSeconds)
{
	SearchLight->UpdateSearchLight(DeltaSeconds, GetLookRotation(), IsSearchLightAlert(), IsAlive());
}

void APDGunAICharacter::BeginPlay()
{
	Super::BeginPlay();
	// 레이드가 이미 시작돼 인원 미달로 Super에서 삭제됐으면 EndPlay가 끝났다. 장비·구독을 다시 만들지 않는다.
	if (IsActorBeingDestroyed()) return;
	if (UPDHealthComponent* Health = GetHealthComponent())
	{
		Health->OnLifeStateChanged.AddUniqueDynamic(this, &ThisClass::HandleLifeStateChanged);
	}
	if (!HasAuthority()) return;
	// 플레이어 총알은 서버가 판정한다. 호스트 화면 밖에 있어도 팔·덮개의 물리 바디가 실제 자세를 따른다.
	if (USkeletalMeshComponent* Body = GetMesh())
	{
		Body->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
	}
	ApplyMaxHealth();
	AIEquipment->RefreshEquipment();
}

void APDGunAICharacter::PossessedBy(AController* NewController)
{
	Super::PossessedBy(NewController);
	WeaponControl->GrantAttackAbility(AttackAbilityClass);
	if (!HasAuthority()) return;
	ApplyMaxHealth();
	AIEquipment->RefreshEquipment();
}

void APDGunAICharacter::ApplyMaxHealth()
{
	if (bHealthApplied || !HasAuthority() || !IsAlive()) return;
	UPDAbilitySystemComponent* ASC = GetPDAbilitySystemComponent();
	if (!ASC || !ASC->GetSet<UPDHealthAttributeSet>()) return;
	ASC->SetNumericAttributeBase(UPDHealthAttributeSet::GetMaxHealthAttribute(), MaxHealth);
	ASC->SetNumericAttributeBase(UPDHealthAttributeSet::GetHealthAttribute(), MaxHealth);
	if (AttackPowerBonus > 0.f && ASC->GetSet<UPDCombatAttributeSet>())
	{
		ASC->SetNumericAttributeBase(UPDCombatAttributeSet::GetAttackPowerAttribute(), AttackPowerBonus);
	}
	bHealthApplied = true;
}

void APDGunAICharacter::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UPDHealthComponent* Health = GetHealthComponent())
	{
		Health->OnLifeStateChanged.RemoveDynamic(this, &ThisClass::HandleLifeStateChanged);
	}
	Super::EndPlay(EndPlayReason);
}

void APDGunAICharacter::Tick(const float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	UpdateSearchLight(DeltaSeconds);
}

void APDGunAICharacter::HandleLifeStateChanged(const EPDLifeState PreviousState, const EPDLifeState NewState)
{
	if (NewState != EPDLifeState::Dead || bDiedPresented) return;
	bDiedPresented = true;
	// 래그돌은 캡슐을 떠나므로 빈 자리에서 총알을 막지 않게 끈다.
	HitAssist->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	OnDeathPresented();
	if (!IsNetMode(NM_DedicatedServer))
	{
		const FVector Location = GetActorLocation();
		if (DeathSound) UGameplayStatics::PlaySoundAtLocation(this, DeathSound, Location, FRotator::ZeroRotator,
			1.0f, 1.0f, 0.0f, DeathSoundAttenuation);
		if (DeathEffect) UNiagaraFunctionLibrary::SpawnSystemAtLocation(this, DeathEffect, Location, GetActorRotation());
	}
	BP_OnDied();
}
