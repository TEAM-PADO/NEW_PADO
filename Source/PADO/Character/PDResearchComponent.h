#pragma once

#include "CoreMinimal.h"
#include "ActiveGameplayEffectHandle.h"
#include "AttributeSet.h"
#include "Components/ActorComponent.h"
#include "GameplayTagContainer.h"
#include "PDResearchComponent.generated.h"

class UDataTable;
class UPDServiceComponent;

/** 연구 항목 하나가 들어가는 곳이다. */
enum class EPDResearchTarget : uint8
{
	Attribute,
	BaseSlots,
	BaseWeight
};

/** 연구 항목 하나가 어디에 어떻게 들어가는가다. */
struct FPDResearchEffect
{
	/** Research.csv(DT_ServiceResearch)의 행 이름이다. */
	FName ResearchId;
	EPDResearchTarget Target = EPDResearchTarget::Attribute;
	/** Target이 Attribute일 때 쓴다. */
	FGameplayAttribute Attribute;
	FGameplayTag MagnitudeTag;
	/** 표의 값에 곱한다. 시간·반경 감소는 표에 음수로 적혀 있어 양수 감소량으로 바꾼다. */
	float Scale = 1.0f;
};

/**
 * 플레이어의 개인 연구 단계를 실제 효과로 건다. PlayerState에 붙는다.
 *
 * 단계는 컨트롤러의 NPC 서비스(UPDServiceComponent)가 가진 것을 그대로 읽고, 사본을 두지 않는다. 서버에서
 * 서비스의 변경 알림(OnRuntimeChanged)마다 다시 계산한다. 연구 구입과 저장 복원(Apply) 모두 이 알림을 보낸다.
 * 표의 Value n이 단계 n까지의 누적 효과라 이전 단계 효과를 바꾼다(쌓지 않는다). 속성 연구는 무한 GE
 * (UPDGE_ResearchStats) 하나의 값을 제자리에서 바꾸고, 기본 칸·휴대 무게는 인벤토리의 출처별 보너스로 넘긴다.
 * 연구 칸 물품이 제자리로 돌아오도록, 저장 복원은 서비스 복원 다음에 인벤토리 저장을 되살린다.
 */
UCLASS(ClassGroup = (PD))
class PADO_API UPDResearchComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UPDResearchComponent();

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	/** 연구 항목 전체다. 연구 ID와 효과의 대응은 이 목록에만 있다. */
	static const TArray<FPDResearchEffect>& GetEffects();

	/** 인벤토리 보너스의 출처 이름이다. */
	static const FName CapacityBonusSource;

	/** 받은 단계다. 서비스가 없으면 0이다. */
	int32 GetResearchLevel(FName ResearchId) const;

	/**
	 * 서버에서 지금 단계의 효과를 다시 건다. ASC가 초기화되기 전에는 아무것도 하지 않는다. 몸이 ASC에 연결될 때
	 * (APDCharacterBase::InitializeAbilitySystem)와 리스폰으로 효과가 지워졌을 때 다시 불린다.
	 */
	void RefreshEffects();

	/** 서버에서 주인(PlayerState)의 컨트롤러 서비스를 다시 찾아 구독한다. BeginPlay와 주인이 바뀔 때 부른다. */
	void RefreshServiceBinding();

private:
	void BindService(UPDServiceComponent* Service);
	void UnbindService();
	/** 단계 n의 값은 표의 n번째 값이다. 표보다 높은 단계는 마지막 값을 쓴다. */
	float ValueOf(const FPDResearchEffect& Effect, const UDataTable& Table) const;

	TWeakObjectPtr<UPDServiceComponent> BoundService;
	FDelegateHandle ServiceChangedHandle;
	FActiveGameplayEffectHandle EffectHandle;
	/** 마지막으로 건 속성 값이다. 단계가 그대로인 알림(돈 변화 등)에 효과를 다시 보내지 않으려고 둔다. */
	TMap<FGameplayTag, float> AppliedMagnitudes;
};
