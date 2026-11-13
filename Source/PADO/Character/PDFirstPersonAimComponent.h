#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Components/PrimitiveComponent.h"
#include "PDFirstPersonAimComponent.generated.h"

class APDWorldItemActor;
class UAnimSequenceBase;
class UPDFirstPersonAimAnimInstance;
class UPDItemFirstPersonAimTrait;
class USkeletalMeshComponent;
class UStaticMeshComponent;
struct FMinimalViewInfo;
struct FStreamableHandle;

/**
 * 조준(Aiming) 단계를 사수 화면에서 1인칭으로 보여 준다.
 *
 * 손에 든 무기에 First Person Aim Trait이 있을 때만 동작한다. 조준하면 카메라를 3인칭 위치에서
 * 눈으로 옮기고, 전환이 SwapAlpha를 넘는 순간 1인칭 총을 보이고 몸·장비·손의 총을 사수에게서
 * 가린다(엔진 1인칭 렌더링의 World Space Representation). 가린 몸은 다른 플레이어에게 그대로
 * 보이고 그림자도 남는다. 조준을 풀면 1인칭 총을 바로 숨기고 카메라가 돌아가는 도중에 몸을 되돌린다.
 *
 * 1인칭 총은 보이지 않는 리그의 소켓에 붙어 리그 애니메이션으로 움직인다. 리그는 매 프레임 조준기
 * 소켓이 화면 중앙의 시선 위에 오도록 놓는다. 느린 치우침만 되돌리므로 발사 반동처럼 빠른 움직임은 보인다.
 *
 * 화면 표현만 다룬다. 이 머신의 로컬 플레이어에게만 만들고 복제하지 않는다. 판정은 카메라
 * 위치에서 화면 중앙으로 나가며(Aim Line Trace Targeting), 그 규칙은 무기 데이터가 정한다.
 */
UCLASS(ClassGroup = (PD), meta = (BlueprintSpawnableComponent))
class PADO_API UPDFirstPersonAimComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UPDFirstPersonAimComponent();

	/**
	 * 소유 캐릭터의 카메라 계산 마지막에 부른다. 전환 비율만큼 시점을 눈으로 옮기고,
	 * 1인칭 화면이면 1인칭 화각·크기를 넣고 리그를 시점에 맞춘다.
	 */
	void ApplyToView(float DeltaSeconds, FMinimalViewInfo& InOutView);

	/** 사수 화면이 1인칭인가. 몸을 가리고 있는 동안이다. */
	UFUNCTION(BlueprintPure, Category = "PADO|Aim")
	bool IsFirstPersonViewActive() const { return bBodyHidden; }

	/** 3인칭 카메라(0)에서 눈(1)까지의 전환 비율이다. */
	UFUNCTION(BlueprintPure, Category = "PADO|Aim")
	float GetViewBlendAlpha() const { return ViewBlendAlpha; }

	/**
	 * 시점 기준 리그 변환이다. 리그 기준 조준기 변환(SightInRig)을 시선 위 SightDistance 지점에 두고
	 * 조준기의 X축을 시선 방향에 맞춘다.
	 */
	static FTransform MakeRigFromView(const FTransform& SightInRig, float SightDistance);

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void TickComponent(
		float DeltaTime,
		ELevelTick TickType,
		FActorComponentTickFunction* ThisTickFunction) override;

	/** 3인칭 카메라에서 눈으로 옮겨 가는 속도다(1/초). 클수록 빠르며 12면 약 0.2~0.3초에 도착한다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "First Person Aim", meta = (ClampMin = "0.1"))
	float ViewBlendSpeed = 12.0f;

	/** 전환 비율이 이 값을 넘으면 1인칭 총을 보이고 몸을 가린다. 돌아갈 때는 이 값 아래에서 몸을 되돌린다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "First Person Aim", meta = (ClampMin = "0.01", ClampMax = "1.0"))
	float SwapAlpha = 0.8f;

	/** 1인칭 총을 그리는 화각이다(도). 0이면 화면 화각과 같다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "First Person Aim", meta = (ClampMin = "0.0", ClampMax = "170.0", Units = "deg"))
	float FirstPersonFieldOfView = 0.0f;

	/**
	 * 1인칭 총을 카메라 쪽으로 줄이는 비율이다. 화면에서는 같은 크기로 보이며, 작을수록 벽에 붙어도
	 * 총이 벽을 뚫고 보이지 않는다.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "First Person Aim", meta = (ClampMin = "0.01", ClampMax = "1.0"))
	float FirstPersonScale = 0.6f;

	/**
	 * 조준기를 화면 중앙에 되돌리는 속도다(1/초). 이보다 느린 치우침(대기 자세의 흔들림)은 사라지고
	 * 빠른 움직임(발사 반동)은 보인다.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "First Person Aim", meta = (ClampMin = "0.0"))
	float SightAlignSpeed = 4.0f;

	/** 앉기·일어서기 때 눈높이를 옮기는 속도다(1/초). 눈높이는 캐릭터의 Base Eye Height·Crouched Eye Height다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "First Person Aim", meta = (ClampMin = "0.1"))
	float EyeHeightInterpSpeed = 12.0f;

private:
	/** 이 머신에서 이 캐릭터를 조종하는 로컬 플레이어인가. */
	bool IsLocalPlayerViewer() const;

	/** 손 아이템이 바뀌었다. 지난 1인칭 표현을 치우고 새 무기의 애셋을 불러온다. */
	void ResetForItem(APDWorldItemActor* NewItem);
	void HandleAssetsLoaded(TWeakObjectPtr<APDWorldItemActor> LoadedItem);
	void BuildPresentation();
	void ClearPresentation();

	void HandleLocalShotFired(APDWorldItemActor* Item);

	void SetGunShown(bool bShown);
	void SetBodyHidden(bool bHidden);
	void UpdateEyeHeight(float DeltaSeconds);
	FVector GetEyeLocation() const;
	void AlignRigToView(float DeltaSeconds, const FMinimalViewInfo& View);

	UPROPERTY(Transient)
	TObjectPtr<USkeletalMeshComponent> RigComponent;

	UPROPERTY(Transient)
	TObjectPtr<USkeletalMeshComponent> GunComponent;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMeshComponent>> PartComponents;

	/** 지금 손 아이템의 Trait이다. 아이템 정의가 소유하므로 정의가 살아 있는 동안 유효하다. */
	UPROPERTY(Transient)
	TObjectPtr<const UPDItemFirstPersonAimTrait> ActiveTrait;

	UPROPERTY(Transient)
	TObjectPtr<UAnimSequenceBase> GunFireAnimation;

	TWeakObjectPtr<APDWorldItemActor> ActiveItem;
	TSharedPtr<FStreamableHandle> LoadHandle;
	FDelegateHandle ShotFiredHandle;

	/** 가린 몸 쪽 컴포넌트와 원래 1인칭 렌더링 설정이다. 되돌릴 때 쓴다. */
	TArray<TPair<TWeakObjectPtr<UPrimitiveComponent>, EFirstPersonPrimitiveType>> HiddenBodyPrimitives;

	float ViewBlendAlpha = 0.0f;
	bool bPresentationReady = false;
	bool bGunShown = false;
	bool bBodyHidden = false;

	float EyeHeight = 0.0f;
	bool bEyeHeightValid = false;

	/** 조준기를 맞출 때 쓰는 리그 기준 조준기 변환의 느린 평균이다. */
	FTransform SmoothedSightInRig = FTransform::Identity;
	bool bSightAligned = false;
};
