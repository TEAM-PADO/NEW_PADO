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

/** 서버의 확정 결과만 소유 클라이언트에 전달하는 UI 연출용 채널. 게임 판정은 변경하지 않는다. */
UCLASS(NotPlaceable, Transient)
class PADO_API APDHitFeedbackRelay : public AActor
{
	GENERATED_BODY()
public:
	APDHitFeedbackRelay();
	/** 서버가 확정한 피해량과 맞은 자리를 함께 보냅니다. 피해 숫자는 화면에서 다시 계산하지 않습니다. */
	UFUNCTION(Client, Unreliable)
	void ClientShowConfirmedHit(EPDHitMarkerKind Kind, float Damage, FVector_NetQuantize Location);
};

/** 기존 AI 체력의 확정 피해 이벤트를 구독한다. 빗나감·벽·예측 사격에는 반응하지 않는다. */
UCLASS()
class PADO_API UPDHitFeedbackSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()
public:
	virtual void OnWorldBeginPlay(UWorld& World) override;
	virtual void Deinitialize() override;
	/** 서버 피해 Spec의 PD.Damage.Part.Head만 읽는다. 뼈 이름이나 무기 설정을 UI에서 재판정하지 않는다. */
	static bool IsConfirmedHeadshot(const FGameplayEffectSpec& Spec);
	/** 보스는 머리 배율이 없어 항상 관통 X입니다. 막힘은 전투의 명중 결과(L-11)가 생기면 그 값을 따릅니다. */
	static EPDHitMarkerKind ClassifyHit(const FGameplayEffectSpec& Spec, const AActor* Target);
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
