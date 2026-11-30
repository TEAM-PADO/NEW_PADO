#include "PDAIShotNoticeSubsystem.h"

#include "PDAIShotReconstruction.h"
#include "PDNoiseMessage.h"
#include "PADO/AI/Components/PDAIThreatMemoryComponent.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"

bool UPDAIShotNoticeSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	const UWorld* World = Cast<UWorld>(Outer);
	return World && World->IsGameWorld() && Super::ShouldCreateSubsystem(Outer);
}

void UPDAIShotNoticeSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	if (InWorld.GetNetMode() == NM_Client || !UGameplayMessageSubsystem::HasInstance(&InWorld)) return;
	NoiseListener = UGameplayMessageSubsystem::Get(&InWorld).RegisterListener(
		TAG_PD_Message_AI_Noise, this, &ThisClass::HandleNoiseMessage);
}

void UPDAIShotNoticeSubsystem::Deinitialize()
{
	if (NoiseListener.IsValid()) NoiseListener.Unregister();
	Memories.Reset();
	Super::Deinitialize();
}

void UPDAIShotNoticeSubsystem::Register(UPDAIThreatMemoryComponent& Memory)
{
	Memories.AddUnique(&Memory);
}

void UPDAIShotNoticeSubsystem::Unregister(UPDAIThreatMemoryComponent& Memory)
{
	Memories.RemoveAll([&Memory](const TWeakObjectPtr<UPDAIThreatMemoryComponent>& Entry)
	{
		return !Entry.IsValid() || Entry.Get() == &Memory;
	});
}

void UPDAIShotNoticeSubsystem::DispatchShot(APawn& Shooter, const FVector& ShotStart, const FVector& Impact, const float SpreadTan)
{
	// 알림 중 기억이 등록·해제될 수 있어 복사본을 돈다.
	const TArray<TWeakObjectPtr<UPDAIThreatMemoryComponent>> Snapshot = Memories;
	for (const TWeakObjectPtr<UPDAIThreatMemoryComponent>& Entry : Snapshot)
	{
		if (UPDAIThreatMemoryComponent* Memory = Entry.Get()) Memory->ReceiveShot(Shooter, ShotStart, Impact, SpreadTan);
	}
}

void UPDAIShotNoticeSubsystem::HandleNoiseMessage(FGameplayTag Channel, const FPDNoiseMessage& Message)
{
	APawn* Shooter = Cast<APawn>(Message.Instigator);
	if (!IsValid(Shooter) || Memories.IsEmpty()) return;
	// 이 총성을 적으로 듣는 기억이 하나라도 있을 때만 한 발을 다시 만든다.
	bool bAnyHostile = false;
	bool bGunshot = false;
	for (const TWeakObjectPtr<UPDAIThreatMemoryComponent>& Entry : Memories)
	{
		const UPDAIThreatMemoryComponent* Memory = Entry.Get();
		if (!Memory || !Memory->IsHostile(Shooter)) continue;
		bAnyHostile = true;
		bGunshot = bGunshot || Message.NoiseTag == Memory->GunshotTag;
	}
	if (!bAnyHostile || !bGunshot) return;
	FVector ShotStart;
	FVector Impact;
	float SpreadTan = 0.0f;
	PDAIShotReconstruction::RebuildShot(*Shooter, ShotStart, Impact, SpreadTan);
	DispatchShot(*Shooter, ShotStart, Impact, SpreadTan);
}
