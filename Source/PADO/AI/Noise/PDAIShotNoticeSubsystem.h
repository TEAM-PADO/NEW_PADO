// 포함 기능
// - 서버에서 사격 소음 메시지를 받아 한 발을 한 번만 다시 만들고(PDAIShotReconstruction), 등록된 AI 기억에 나눠 준다
// - 각 기억이 들리는 거리와 근접 탄(나를 향한 사격)을 스스로 판정한다
#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "GameFramework/GameplayMessageSubsystem.h"
#include "PDAIShotNoticeSubsystem.generated.h"

class APawn;
class UPDAIThreatMemoryComponent;
struct FPDNoiseMessage;

UCLASS()
class PADO_API UPDAIShotNoticeSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()
public:
	void Register(UPDAIThreatMemoryComponent& Memory);
	void Unregister(UPDAIThreatMemoryComponent& Memory);
	/** 한 발을 등록된 기억에 알린다. 시험에서 직접 부른다. */
	void DispatchShot(APawn& Shooter, const FVector& ShotStart, const FVector& Impact, float SpreadTan);

protected:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Deinitialize() override;

private:
	void HandleNoiseMessage(FGameplayTag Channel, const FPDNoiseMessage& Message);
	TArray<TWeakObjectPtr<UPDAIThreatMemoryComponent>> Memories;
	FGameplayMessageListenerHandle NoiseListener;
};
