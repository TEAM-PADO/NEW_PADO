#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "PDCameraFadeComponent.generated.h"

/**
 * 카메라가 내 캐릭터에 가까워지면(견착, 벽에 붙어 카메라가 당겨짐) 사수 화면에서만 몸을 디더로 투명하게 한다.
 *
 * 매 프레임 카메라와 머리 뼈 사이 거리로 페이드 값(0 = 그대로, 1 = 안 보임)을 정해 내 몸 메시들의
 * 커스텀 프리미티브 데이터(FadeDataIndex)에 넣는다. 그 값을 읽는 재질(옷·머리 마스터 재질의 CameraFade)만 반응한다.
 * 이 머신의 로컬 플레이어에게만 동작하고 복제하지 않는다. 1인칭 정조준 중에는 몸이 이미 가려지므로 0이다.
 */
UCLASS(ClassGroup = (PD), meta = (BlueprintSpawnableComponent))
class PADO_API UPDCameraFadeComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UPDCameraFadeComponent();

	/** 지금 넣고 있는 페이드 값(0~MaxFade)이다. */
	UFUNCTION(BlueprintPure, Category = "PADO|Camera")
	float GetCurrentFade() const { return CurrentFade; }

protected:
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	/** 내 캐릭터(로컬 조종)에서만 틱한다. 조종자가 바뀌면 다시 정한다. */
	UFUNCTION()
	void HandleControllerChanged(APawn* Pawn, AController* OldController, AController* NewController);
	void RefreshTickEnabled();

	/** 카메라가 머리에서 이 거리보다 가까워지면 투명해지기 시작한다(cm). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Camera Fade", meta = (ClampMin = "1", Units = "cm"))
	float FadeStartDistance = 90.0f;

	/** 이 거리에서 가장 투명하다(cm). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Camera Fade", meta = (ClampMin = "0", Units = "cm"))
	float FadeEndDistance = 35.0f;

	/** 가장 투명할 때의 페이드 값이다. 1이면 완전히 사라지고, 작게 두면 윤곽이 남는다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Camera Fade", meta = (ClampMin = "0", ClampMax = "1"))
	float MaxFade = 0.85f;

	/** 페이드 값이 이 이상이면 헤어(Groom: 머리·눈썹·속눈썹)를 사수 화면에서 숨긴다(헤어는 디더 페이드를 못 받음). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Camera Fade", meta = (ClampMin = "0", ClampMax = "1"))
	float GroomHideFade = 0.45f;

	/** 헤어와 함께 숨길 컴포넌트 이름(디더를 못 받는 재질, 예: 얼굴·두피 피부). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Camera Fade")
	TArray<FName> HideWithGroomComponentNames = { TEXT("Face") };

	/** 페이드 값이 목표를 따라가는 속도다(1/초). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Camera Fade", meta = (ClampMin = "0.1"))
	float FadeInterpSpeed = 10.0f;

	/** 거리를 잴 몸 메시의 뼈다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Camera Fade")
	FName HeadBoneName = TEXT("head");

	/** 페이드 값을 넣을 커스텀 프리미티브 데이터 번호다. 재질의 CameraFade와 같아야 한다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Camera Fade", meta = (ClampMin = "0", ClampMax = "35"))
	int32 FadeDataIndex = 8;

private:
	void ApplyFade(float Fade);

	float CurrentFade = 0.0f;
	float AppliedFade = -1.0f;
};
