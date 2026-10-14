// Copyright PADO. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Subsystems/WorldSubsystem.h"
#include "PDHitFeedbackSubsystem.generated.h"

class APlayerController;
class UPDHealthAttributeSet;
struct FGameplayEffectSpec;

/** 서버의 확정 결과만 소유 클라이언트에 전달하는 UI 연출용 채널. 게임 판정은 변경하지 않는다. */
UCLASS(NotPlaceable, Transient)
class PADO_API APDHitFeedbackRelay : public AActor
{
	GENERATED_BODY()
public:
	APDHitFeedbackRelay();
	UFUNCTION(Client, Unreliable)
	void ClientShowConfirmedHit(bool bHeadshot);
};

/** 기존 AI 체력의 확정 피해 이벤트를 구독한다. 빗나감·벽·예측 사격에는 반응하지 않는다. */
UCLASS()
class PADO_API UPDHitFeedbackSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()
public:
	virtual void OnWorldBeginPlay(UWorld& World) override;
	virtual void Deinitialize() override;
	static bool IsConfirmedHeadshot(const FGameplayEffectSpec& Spec);
private:
	friend class FPDConfirmedHitTest;
	void BindEnemies();
	void BindEnemy(AActor* Actor);
	void HandleActorSpawned(AActor* Actor);
	APDHitFeedbackRelay* GetRelay(APlayerController* Controller);
	FTimerHandle BindTimer;
	FDelegateHandle SpawnHandle;
	TMap<TWeakObjectPtr<const UPDHealthAttributeSet>, FDelegateHandle> DamageBindings;
	TMap<TWeakObjectPtr<APlayerController>, TWeakObjectPtr<APDHitFeedbackRelay>> Relays;
};
