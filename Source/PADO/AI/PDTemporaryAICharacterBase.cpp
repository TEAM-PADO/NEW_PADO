#include "PDTemporaryAICharacterBase.h"
#include "Net/UnrealNetwork.h"

APDTemporaryAICharacterBase::APDTemporaryAICharacterBase()
{
	bReplicates = true;
}

void APDTemporaryAICharacterBase::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(APDTemporaryAICharacterBase, LifeState);
}

void APDTemporaryAICharacterBase::SetTemporaryLifeState(EPDTemporaryLifeState NewState)
{
	if (HasAuthority())
	{
		LifeState = NewState;
	}
}
