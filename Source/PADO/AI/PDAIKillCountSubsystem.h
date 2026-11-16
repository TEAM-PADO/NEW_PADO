#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "GameFramework/GameplayMessageSubsystem.h"
#include "PDAIKillCountSubsystem.generated.h"

class APlayerState;
class APDAICharacterBase;
struct FPDLifeStateChangedMessage;

/** 서버의 AI·보스 처치를 마지막 공격자별로 집계한다. 월드 이동 시 자동으로 사라진다. */
UCLASS()
class PADO_API UPDAIKillCountSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual void OnWorldBeginPlay(UWorld& World) override;
	virtual void Deinitialize() override;

	bool IsTrackingKills() const { return LifeStateHandle.IsValid(); }

	/** 서버에서 조회한다. 기록이 없으면 정상적인 0킬이다. 클라이언트로 복제하지 않는다. */
	UFUNCTION(BlueprintPure, BlueprintAuthorityOnly, Category = "PADO|AI|KillCount")
	int32 GetKillCount(APlayerState* Player) const;

	/** 같은 월드에서 새 레이드를 시작할 때 코어가 호출한다. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "PADO|AI|KillCount")
	void ResetKillCounts();

private:
	void HandleLifeStateChanged(FGameplayTag Channel, const FPDLifeStateChangedMessage& Message);
	FGameplayMessageListenerHandle LifeStateHandle;
	TMap<TWeakObjectPtr<APlayerState>, int32> KillCounts;
	TSet<TWeakObjectPtr<APDAICharacterBase>> CountedEnemies;
};
