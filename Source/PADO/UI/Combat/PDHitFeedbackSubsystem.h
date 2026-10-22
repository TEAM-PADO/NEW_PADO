// Copyright PADO. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Subsystems/WorldSubsystem.h"
#include "UI/Combat/Enum/PDHitMarkerKind.h"
#include "PDHitFeedbackSubsystem.generated.h"

class APlayerController;
class UPDHealthAttributeSet;
struct FGameplayEffectSpec;
struct FPDDamageEvent;

/** 서버의 확정 결과만 소유 클라이언트에 전달하는 UI 연출용 채널. 게임 판정은 변경하지 않는다. */
UCLASS(NotPlaceable, Transient)
class PADO_API APDHitFeedbackRelay : public AActor
{
	GENERATED_BODY()
public:
	APDHitFeedbackRelay();
	/**
	 * 서버가 확정한 명중 종류·피해량·맞은 자리와, 이 명중으로 대상의 체력이 0이 됐는지(처치),
	 * 투사체 폭발(수류탄) 피해인지를 함께 보냅니다. 피해 숫자는 화면에서 다시 계산하지 않습니다.
	 */
	UFUNCTION(Client, Unreliable)
	void ClientShowConfirmedHit(EPDHitMarkerKind Kind, float Damage, FVector_NetQuantize Location, bool bKilled, bool bExplosion);
};

/** 기존 AI 체력의 확정 피해 이벤트를 구독한다. 빗나감·벽·예측 사격에는 반응하지 않는다. */
UCLASS()
class PADO_API UPDHitFeedbackSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()
public:
	virtual void OnWorldBeginPlay(UWorld& World) override;
	virtual void Deinitialize() override;
	/** 서버가 피해 Spec에 남긴 머리 명중 표시(Damage.Part.Head)를 읽습니다. */
	static bool IsConfirmedHeadshot(const FGameplayEffectSpec& Spec);
	/** 방어구에 막혔으면 머리여도 막힘, 아니면 머리·관통입니다. 대상 종류로 따로 나누지 않습니다. */
	static EPDHitMarkerKind ClassifyHit(const FPDDamageEvent& Event);
	/** 맞은 자리입니다. 명중 정보가 없으면 대상 위치입니다. */
	static FVector GetHitLocation(const FGameplayEffectSpec& Spec, const AActor* Target);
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
