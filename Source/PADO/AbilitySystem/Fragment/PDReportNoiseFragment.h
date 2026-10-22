#pragma once

#include "CoreMinimal.h"
#include "PADO/AbilitySystem/Fragment/PDActionFragment.h"
#include "PDReportNoiseFragment.generated.h"

/** AI 소음의 발생 위치다. 발생자는 행동한 SourceActor이고, 투사체처럼 Pawn이 아니면 그 Instigator다. */
UENUM(BlueprintType)
enum class EPDNoiseLocationMode : uint8
{
	/** ApplicationScope로 선택한 소스 또는 대상 액터. */
	Actor,
	/** EffectSourceObject 액터 또는 컴포넌트의 소유 액터(무기 등). */
	SourceObject,
	/** 실제 명중의 ImpactPoint. 명중 결과가 없으면 소음을 내지 않는다. */
	HitLocation
};

/**
 * 서버에서 AI 청각용 소음 이벤트를 보고한다. 실제 사운드 재생이나 행동 비용 검사는 하지 않는다.
 * 비용·필수 처리 뒤에 배치하며, Hook의 실행 횟수가 소음 발생 횟수다.
 */
UCLASS(EditInlineNew, DefaultToInstanced, meta = (DisplayName = "Report AI Noise"))
class PADO_API UPDReportNoiseFragment : public UPDActionFragment
{
	GENERATED_BODY()

public:
	UPDReportNoiseFragment();
	virtual bool Validate(FString& OutError) const override;
	virtual bool SupportsDeferredExecution() const override;
	virtual bool CanExecute(const FPDActionExecutionContext& Context, FString& OutError) const override;
	virtual bool Execute(const FPDActionExecutionContext& Context) const override;

	/** 엔진 청각 거리와 MaxRange에 곱하는 배율. 실제 오디오 볼륨과 무관하다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Settings", meta = (ClampMin = "0.001"))
	float Loudness = 1.0f;

	/** 소음 거리 제한. 0이면 별도 제한 없이 AI의 HearingRange를 따른다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Settings", meta = (ClampMin = "0.0", Units = "cm"))
	float MaxRange = 1000.0f;

	/** Gunshot 등 AI가 소음 종류를 구분할 이름. 비워 둬도 보고한다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Settings")
	FName NoiseTag = NAME_None;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Settings")
	EPDNoiseLocationMode LocationMode = EPDNoiseLocationMode::Actor;

	/** 선택한 액터의 SceneComponent 소켓 위치. 찾지 못하면 소음을 내지 않는다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Settings",
		meta = (EditCondition = "LocationMode != EPDNoiseLocationMode::HitLocation"))
	FName SocketName = NAME_None;

private:
	bool ResolveNoiseLocation(const FPDActionExecutionContext& Context, FVector& OutLocation) const;
};
