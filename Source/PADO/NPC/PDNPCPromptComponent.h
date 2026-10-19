// Copyright PADO. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "PDNPCPromptComponent.generated.h"

class APlayerController;
class UWidgetComponent;

/**
 * NPC에 붙이면 머리 위 이름표와 몸 옆 "[E] 대화" 카드를 띄운다.
 * 이름표는 `UPDUISettings::NPCNameTagDistance` 안에서 보인다. "[E] 대화"는 로컬 플레이어의 상호작용 컴포넌트가 실제로
 * 이 NPC를 고를 때만 보이므로, 안내가 뜬 NPC와 E로 상호작용되는 NPC가 같다.
 * 창이 열려 있거나 벽에 가리거나 화면 밖이면 숨긴다. 표시만 하며 서버에는 아무것도 보내지 않는다.
 */
UCLASS(ClassGroup = (PD), meta = (BlueprintSpawnableComponent))
class PADO_API UPDNPCPromptComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UPDNPCPromptComponent();

	/** 머리 위 이름이다. 비우면 NameKey의 ST_NPC 문구를 쓴다. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "PADO|NPC")
	FText DisplayName;

	/** DisplayName이 비었을 때 ST_NPC에서 찾을 이름 키다. */
	UPROPERTY(EditAnywhere, Category = "PADO|NPC")
	FString NameKey;

	/** 행동 안내다. 비우면 ActionKey의 ST_NPC 문구, 그것도 비면 "대화"를 쓴다. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "PADO|NPC")
	FText ActionText;

	/** ActionText가 비었을 때 ST_NPC에서 찾을 행동 키다. */
	UPROPERTY(EditAnywhere, Category = "PADO|NPC")
	FString ActionKey;

	/** 이름표 높이(액터 루트 기준, cm)다. */
	UPROPERTY(EditAnywhere, Category = "PADO|NPC")
	float NameHeight = 200.f;

	/** 행동 카드 높이(액터 루트 기준, cm)다. */
	UPROPERTY(EditAnywhere, Category = "PADO|NPC")
	float ActionHeight = 115.f;

	/** 행동 카드를 카메라 오른쪽으로 비켜 두는 거리(cm)다. 몸을 가리지 않게 한다. */
	UPROPERTY(EditAnywhere, Category = "PADO|NPC")
	float ActionSideOffset = 40.f;

	/** 표시 여부를 다시 판단하는 간격(초)이다. */
	UPROPERTY(EditAnywhere, Category = "PADO|NPC", meta = (ClampMin = "0.02"))
	float UpdateInterval = 0.1f;

	/** 상호작용 대상이고, 열린 창이 없고, 화면에 보이는 위치일 때만 안내를 띄운다. */
	static bool ShouldShow(bool bIsInteractionTarget, bool bWindowOpen, bool bAnchorVisible)
	{
		return bIsInteractionTarget && !bWindowOpen && bAnchorVisible;
	}

	/** 이름표는 표시 거리 안이고, 열린 창이 없고, 화면에 보이는 위치일 때 띄운다. */
	static bool ShouldShowName(float Distance, float MaxDistance, bool bWindowOpen, bool bAnchorVisible)
	{
		return Distance <= MaxDistance && !bWindowOpen && bAnchorVisible;
	}

	bool IsPromptVisible() const;
	/** 이름표에 쓰는 이름이다. DisplayName, NameKey 순으로 고른다. */
	FText ResolveName() const;
	/** 행동 카드에 쓰는 안내다. ActionText, ActionKey, "대화" 순으로 고른다. */
	FText ResolveAction() const;

protected:
	virtual void BeginPlay() override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

private:
	UWidgetComponent* CreateCard(const TCHAR* Name, const FVector2D& Pivot, float Height);
	bool IsInteractionTarget(const APlayerController* Player) const;
	bool IsAnchorVisible(const APlayerController* Player, const FVector& Anchor) const;
	void HideCards();
	/** 서비스 NPC면 이름표 위 의뢰 표시("!"·"?")를 맞춘다. 진행·인벤토리 개정이 바뀔 때만 다시 계산한다. */
	void RefreshQuestMarker(const APlayerController* Player);

	bool bMarkerKnown = false;
	int64 MarkerProgressRevision = -1;
	int64 MarkerInventoryRevision = -1;

	UPROPERTY(Transient)
	TObjectPtr<UWidgetComponent> NameCard;

	UPROPERTY(Transient)
	TObjectPtr<UWidgetComponent> ActionCard;
};
