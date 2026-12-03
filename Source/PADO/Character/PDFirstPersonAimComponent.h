#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Components/PrimitiveComponent.h"
#include "PDFirstPersonAimComponent.generated.h"

class APDWorldItemActor;
class ATPSCharacterBase;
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
	 * 1인칭 화면이면 1인칭 총 Muzzle 소켓이 화면에 보이는 위치(1인칭 크기 보정 포함)를 돌려준다.
	 * 트레이서 같은 효과의 시작점으로 쓴다. 1인칭 화면이 아니면 false다.
	 */
	bool GetFirstPersonMuzzleLocation(FVector& OutLocation) const;

	/** 배율 조준경으로 확대한 만큼 시점 회전 감도에 곱할 값이다(확대 없으면 1). */
	UFUNCTION(BlueprintPure, Category = "PADO|Aim")
	float GetLookSensitivityScale() const { return bBodyHidden ? LookSensitivityScale : 1.0f; }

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

	/** 1인칭 정조준 중 화면 피사계 심도(가까운 물체 흐림)를 끈다. 맵 후처리가 눈앞 조준경 렌즈·조준기를 흐리지 않게 한다(정조준 §9). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "First Person Aim")
	bool bDisableDepthOfFieldWhileAiming = true;

	/** 총이 이만큼 올라왔을 때(0~1) 피사계 심도를 끈다. 들어 올리는 중에 바꿔 흐림이 꺼지는 순간이 덜 보이게 한다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "First Person Aim", meta = (ClampMin = "0.0", ClampMax = "1.0", EditCondition = "bDisableDepthOfFieldWhileAiming"))
	float DepthOfFieldOffRaiseAlpha = 0.5f;

	/**
	 * 렌즈 속 확대 화면의 해상도 = 렌즈가 지금 화면에서 차지하는 지름(픽셀) × 이 비율이다(정조준 §14).
	 * 256 ~ 총의 Scope Texture Size 사이로 맞춘다. 1이면 화면과 같은 선명도, 낮출수록 GPU 비용이 준다.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "First Person Aim|Scope", meta = (ClampMin = "0.25", ClampMax = "2.0"))
	float ScopeResolutionScale = 0.75f;

	/** 1인칭 총이 나타난 뒤 내린 자세에서 조준 위치로 올라오는 시간이다(초). 0이면 바로 조준 위치에 나타난다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "First Person Aim|Raise", meta = (ClampMin = "0.0", Units = "s"))
	float RaiseDuration = 0.2f;

	/** 들어 올리기 시작 자세의 위치 차이(시선 기준 cm, X 앞·Y 오른쪽·Z 위)다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "First Person Aim|Raise")
	FVector RaiseLocationOffset = FVector(-4.0, 3.0, -6.0);

	/** 들어 올리기 시작 자세의 회전 차이(시선 기준, 숙임·기울임)다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "First Person Aim|Raise")
	FRotator RaiseRotationOffset = FRotator(-10.0, 0.0, 15.0);

	/** 배율 조준경 렌즈 속 화면이 어두운 상태에서 밝아지는 시간이다(초). 0이면 바로 보인다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "First Person Aim|Raise", meta = (ClampMin = "0.0", Units = "s"))
	float ScopeFadeInTime = 0.15f;

	/** 총이 나타난 뒤 렌즈가 밝아지기 시작할 때까지 기다리는 시간이다(초). 총이 거의 올라온 뒤 보이게 한다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "First Person Aim|Raise", meta = (ClampMin = "0.0", Units = "s"))
	float ScopeFadeInDelay = 0.1f;

	/** 조준경을 풀 때 흔들림이 0으로 줄어드는 속도다(1/초, 클수록 빨리). 0이면 바로 없앤다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "First Person Aim|Sway", meta = (ClampMin = "0.0"))
	float SwayExitInterpSpeed = 10.0f;

	/** 1인칭 총이 다 올라온 비율(0~1, 감속 적용)이다. */
	UFUNCTION(BlueprintPure, Category = "PADO|First Person Aim")
	float GetRaiseAlpha() const { return RaiseAlpha; }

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

	/** 리그 뼈를 따라 그리는 팔 메시들(정조준 §23). 총과 함께 보이고 숨는다. */
	UPROPERTY(Transient)
	TArray<TObjectPtr<USkeletalMeshComponent>> ArmComponents;

	/** 렌즈 속 확대(배율 조준경): 렌즈 원판, 확대 장면 캡처와 그 렌더 타깃이다. */
	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> ScopeLensComponent;

	UPROPERTY(Transient)
	TObjectPtr<class USceneCaptureComponent2D> ScopeCapture;

	UPROPERTY(Transient)
	TObjectPtr<class UTextureRenderTarget2D> ScopeTarget;

	/** 렌즈 재질(밝기로 서서히 보이기)과 원래 밝기다. */
	UPROPERTY(Transient)
	TObjectPtr<class UMaterialInstanceDynamic> LensDynamic;
	float LensBaseBrightness = 1.0f;

	/** 1인칭 총이 나타난 뒤 지난 시간과 감속을 적용한 들어 올리기 비율이다. */
	float RaiseElapsed = 0.0f;
	float RaiseAlpha = 1.0f;
	void UpdateRaise(float DeltaSeconds);
	/** 정조준 §15: 무기의 Scope Sway Angle만큼 조준 방향을 8자로 흔든다(지난번 더한 양을 빼고 새 양을 더함). */
	void UpdateSway(ATPSCharacterBase& Character, float DeltaSeconds);

	void BuildScope();
	void UpdateScope(const FMinimalViewInfo& View);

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
	float LookSensitivityScale = 1.0f;
	/** 흔들림 위상·현재 크기 배수·지금 조준 방향에 더해 둔 양. */
	float SwayTime = 0.0f;
	/** 마지막으로 흔든 무기의 각도·속도(조준경을 푼 뒤 줄어드는 동안 쓴다). */
	float SwayAngle = 0.0f;
	float SwaySpeed = 1.0f;
	float SwayScale = 0.0f;
	FRotator AppliedSway = FRotator::ZeroRotator;
	/** 숨 참기(정조준 §19): 남은 숨(0~1), 숨을 다 써서 더 흔들리는 끝 시각. */
	float BreathLeft = 1.0f;
	/** 사격 반동 동작 크기(1 = 방금 쏨, 0으로 되돌아옴, 정조준 §20 D). */
	float FireKick = 0.0f;
	double ExhaustedUntil = -1.0;
	bool bHoldingBreath = false;

public:
	/** 숨 참는 중인지·남은 숨(0~1). UI 표시용. */
	bool IsHoldingBreath() const { return bHoldingBreath; }
	float GetBreathLeft() const { return BreathLeft; }
	/** 지금 든 조준경에 숨 참기가 있고 정조준 중인지다. */
	bool CanHoldBreath() const;
	/** 숨을 다 써서 잠깐 다시 참을 수 없는 동안인지다. */
	bool IsBreathExhausted() const;
private:
	/** 마지막 1인칭 시점 위치다(1인칭 크기 보정에 쓴다). */
	FVector LastViewLocation = FVector::ZeroVector;
	void HideThirdPersonEffectsForOwner();
	bool bPresentationReady = false;
	bool bGunShown = false;
	bool bBodyHidden = false;

	float EyeHeight = 0.0f;
	bool bEyeHeightValid = false;

	/** 조준기를 맞출 때 쓰는 리그 기준 조준기 변환의 느린 평균이다. */
	FTransform SmoothedSightInRig = FTransform::Identity;
	bool bSightAligned = false;
};
