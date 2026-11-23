#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "PADO/Interaction/Struct/PDInteractionContextStruct.h"
#include "PDInteractionComponent.generated.h"

class UPrimitiveComponent;
class UWorld;

/**
 * 상호작용하는 쪽의 컴포넌트다. 대상을 고르고 서버에 요청한다.
 *
 * 손 닿는 거리는 대상 종류와 무관하게 이 컴포넌트의 값 하나다. 거리는 몸의
 * 기준점에서 대상 충돌체의 가장 가까운 점까지 잰다. 무엇을 할지는 대상(액터나
 * 그 컴포넌트)이 IPDInteractable로 정한다. 대상 액터는 클라이언트가 소유하지 않으므로
 * Server RPC는 언제나 이 컴포넌트가 보낸다.
 */
UCLASS(BlueprintType, ClassGroup = (PD), meta = (BlueprintSpawnableComponent))
class PADO_API UPDInteractionComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UPDInteractionComponent();

	/**
	 * 지금 상호작용할 대상을 골라 요청한다. 입력 계층에서 부른다.
	 * 서버 권한이면 바로 확정하고, 아니면 서버로 보낸다. 반환값은 요청했는지다.
	 */
	UFUNCTION(BlueprintCallable, Category = "PD|Interaction")
	bool TryInteract();

    /** 기본 상호작용 키 해제. 즉시 상호작용은 유지하고 소생만 중단한다. */
    UFUNCTION(BlueprintCallable, Category = "PD|Interaction")
    void ReleaseInteract();

	/**
	 * 서버에서 상호작용을 확정한다.
	 *
	 * 대상의 CanInteract를 다시 호출해 현재 상태와 대상별 접근 조건을 검사한다.
	 * 바닥 아이템은 후보 선택과 서버 확정에서 같은 거리·가림 검사를 사용한다.
	 */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "PD|Interaction")
	bool InteractWithTarget(AActor* Target, UPrimitiveComponent* AimedComponent);

	/**
	 * 시점 Sweep으로 대상을 고른다. 시선에 걸린 것이 없으면 손 닿는 거리 안에서
	 * 가장 가까운 대상을 고른다. 고를 대상이 없으면 false다.
	 */
	UFUNCTION(BlueprintPure, Category = "PD|Interaction")
	bool FindInteractionTarget(
		AActor*& OutTarget,
		UPrimitiveComponent*& OutAimedComponent) const;

	/** HUD 표시용 탐색이다. 후보의 표시 여부는 호출자가 정한다. */
	bool FindInteractionPreviewTarget(float PreviewReach,
		TFunctionRef<bool(AActor*, UPrimitiveComponent*)> AcceptTarget, AActor*& OutTarget) const;

	/**
	 * 몸의 기준점에서 대상 충돌체의 가장 가까운 점까지 거리다.
	 * 잴 수 있는 충돌체가 없으면 기준점끼리 잰다.
	 */
	UFUNCTION(BlueprintPure, Category = "PD|Interaction")
	float GetDistanceToTarget(const AActor* Target) const;

	UFUNCTION(BlueprintPure, Category = "PD|Interaction")
	float GetInteractionReach() const { return InteractionReach; }

	/** 기존 손 닿는 거리 안이고, 몸의 시점에서 대상 위치까지 가려지지 않았는가. */
	UFUNCTION(BlueprintPure, Category = "PD|Interaction")
	bool CanReachTarget(const AActor* Target) const;

	/** Uses the common reach rules for a control on a larger actor. */
	bool CanReachTargetComponent(const UPrimitiveComponent* Component, const FVector& SightPoint) const;

	/**
	 * 대상 액터에서 지금 이 주체와 상호작용할 객체다. 액터가 IPDInteractable을 구현하고 받아들이면
	 * 액터, 아니면 구현한 컴포넌트 중 받아들이는 첫 컴포넌트다. 없으면 null이다.
	 */
	static UObject* FindInteractable(AActor* Target, const FPDInteractionContextStruct& Context);

protected:
	UFUNCTION(Server, Reliable)
	void ServerInteract(AActor* Target, UPrimitiveComponent* AimedComponent);
    UFUNCTION(Server, Reliable) void ServerReleaseInteract();

private:
	bool CanReachInteractionPoint(const AActor* Target, const UPrimitiveComponent* Component, const FVector& SightPoint) const;

	/** 상호작용하는 쪽이 살아 있는가. 빈사·사망이면 아무것과도 상호작용하지 않는다. */
	bool IsOwnerAbleToInteract() const;

	FPDInteractionContextStruct MakeContext(
		UPrimitiveComponent* AimedComponent) const;
	/** 자기 자신이 아닌 대상에서 상호작용할 객체를 찾는다. 없으면 null이다. */
	UObject* ResolveInteractable(
		AActor* Target,
		const FPDInteractionContextStruct& Context) const;
	bool FindAimedTarget(
		const UWorld& World,
		const FPDInteractionContextStruct& BaseContext,
		AActor*& OutTarget,
		UPrimitiveComponent*& OutAimedComponent) const;
	bool FindNearestTarget(
		const UWorld& World,
		float Reach,
		bool bIncludePawns,
		TFunctionRef<bool(AActor*, UPrimitiveComponent*)> AcceptTarget,
		AActor*& OutTarget,
		UPrimitiveComponent*& OutAimedComponent) const;
	float GetDistanceToComponent(const UPrimitiveComponent& Component) const;

	/** 손이 닿는 거리다. 대상 종류와 무관하게 이 값 하나로 판단한다. */
	UPROPERTY(
		EditAnywhere,
		BlueprintReadOnly,
		Category = "PD|Interaction",
		meta = (AllowPrivateAccess = "true", ClampMin = "0.0", Units = "cm"))
	float InteractionReach = 250.0f;

	/** 시점 Sweep의 굵기다. 크게 잡을수록 작은 대상을 조준하기 쉽다. */
	UPROPERTY(
		EditAnywhere,
		BlueprintReadOnly,
		Category = "PD|Interaction",
		meta = (AllowPrivateAccess = "true", ClampMin = "0.0", Units = "cm"))
	float TraceRadius = 24.0f;

	/**
	 * 시점에서 앞으로 탐색할 거리다. 3인칭 카메라가 캐릭터 뒤에 있으므로
	 * 손 닿는 거리보다 길게 잡는다. 걸린 대상은 손 닿는 거리로 다시 거른다.
	 */
	UPROPERTY(
		EditAnywhere,
		BlueprintReadOnly,
		Category = "PD|Interaction",
		meta = (AllowPrivateAccess = "true", ClampMin = "0.0", Units = "cm"))
	float TraceDistance = 900.0f;
};
