#include "PDAICharacterBase.h"

#include "PADO/AbilitySystem/Attribute/PDHealthAttributeSet.h"
#include "PADO/AbilitySystem/Attribute/PDMovementAttributeSet.h"
#include "PADO/AbilitySystem/Component/PDAbilitySystemComponent.h"

APDAICharacterBase::APDAICharacterBase(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	bReplicates = true;
	OwnedAbilitySystem = CreateDefaultSubobject<UPDAbilitySystemComponent>(TEXT("AbilitySystem"));
	OwnedAbilitySystem->SetIsReplicated(true);
	OwnedAbilitySystem->SetReplicationMode(EGameplayEffectReplicationMode::Minimal);
	HealthAttributes = CreateDefaultSubobject<UPDHealthAttributeSet>(TEXT("HealthAttributes"));
	MovementAttributes = CreateDefaultSubobject<UPDMovementAttributeSet>(TEXT("MovementAttributes"));
}

void APDAICharacterBase::BeginPlay()
{
	Super::BeginPlay();
	InitializeOwnedAbilitySystem();
}

void APDAICharacterBase::PossessedBy(AController* NewController)
{
	Super::PossessedBy(NewController);
	InitializeOwnedAbilitySystem();
}

void APDAICharacterBase::InitializeOwnedAbilitySystem()
{
	InitializeAbilitySystem(OwnedAbilitySystem, this);
}
