#pragma once

#include "CoreMinimal.h"
#include "PADO/Item/Trait/PDItemTrait.h"
#include "PDItemFirstPersonAimTrait.generated.h"

class UAnimSequenceBase;
class USkeletalMesh;
class UStaticMesh;
class UMaterialInterface;

/** 1인칭 총에 붙여 보일 부품(조준기 등)이다. */
USTRUCT(BlueprintType)
struct PADO_API FPDFirstPersonAimPart
{
	GENERATED_BODY()

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "First Person Aim")
	TSoftObjectPtr<UStaticMesh> Mesh;

	/** 부품을 붙일 1인칭 총의 소켓이다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "First Person Aim")
	FName SocketName = NAME_None;
};

/**
 * 조준(Aiming) 단계를 1인칭으로 보여 주는 총이다. 넣지 않은 무기는 지금처럼 3인칭으로 조준한다.
 *
 * 사수 화면에만 1인칭 총을 보이고, 다른 플레이어에게는 원래 몸과 손의 총이 보인다.
 * 총은 이 아이템의 Presentation 스켈레탈 메시를 그대로 쓴다. 팔은 보이지 않는 리그 메시가
 * 맡는다. 리그가 아래 애니메이션을 재생하고 총이 리그의 소켓을 따라 움직인다.
 * 1인칭 화면과 재생은 플레이어의 First Person Aim Component가 맡는다.
 *
 * 애셋은 조준할 무기를 손에 들 때 비동기로 불러온다. 다 불러오기 전까지는 3인칭으로 조준한다.
 */
UCLASS(EditInlineNew, DefaultToInstanced, meta = (DisplayName = "First Person Aim"))
class PADO_API UPDItemFirstPersonAimTrait : public UPDItemTrait
{
	GENERATED_BODY()

public:
	/** 팔 역할을 하는 리그 메시다. 보이지 않게 두고 아래 애니메이션으로 총을 움직이는 데만 쓴다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Rig")
	TSoftObjectPtr<USkeletalMesh> RigMesh;

	/** 총을 붙일 리그의 소켓(또는 뼈)이다. 총의 원점이 여기에 맞춰진다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Rig")
	FName RigWeaponSocketName = TEXT("weapon_r");

	/**
	 * 리그의 뼈를 그대로 따라 그릴 팔 메시들(장갑·소매 등, 정조준 §23)이다. 리그는 숨긴 채 이 메시들만 보인다.
	 * 리그와 같은 이름의 뼈를 가진 메시여야 한다(리더 포즈). 비우면 팔 없이 총만 보인다.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Rig")
	TArray<TSoftObjectPtr<USkeletalMesh>> RigVisualMeshes;

	/** 조준 대기 반복 동작이다. 리그 메시와 같은 스켈레톤이어야 한다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Animation")
	TSoftObjectPtr<UAnimSequenceBase> IdleAnimation;

	/** 조준 이동 반복 동작이다. 이동 속도에 따라 대기와 섞는다. 비우면 이동 중에도 대기 동작이다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Animation")
	TSoftObjectPtr<UAnimSequenceBase> MoveAnimation;

	/** 한 발마다 처음부터 재생하는 리그의 사격 동작이다. 비우면 리그는 사격에 반응하지 않는다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Animation")
	TSoftObjectPtr<UAnimSequenceBase> FireAnimation;

	/** 한 발마다 1인칭 총에 재생하는 부품 동작(노리쇠 등)이다. 총 메시의 스켈레톤용이다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Animation")
	TSoftObjectPtr<UAnimSequenceBase> GunFireAnimation;

	/** 1인칭 총에 붙여 보일 부품이다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Sight")
	TArray<FPDFirstPersonAimPart> Parts;

	/**
	 * 눈이 들여다보는 1인칭 총의 소켓이다. 이 소켓을 화면 중앙의 시선 위에 두고,
	 * 소켓의 X축을 시선 방향에 맞춘다. 탄은 언제나 화면 중앙으로 나가므로 조준기가 그곳을 가리킨다.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Sight")
	FName SightSocketName = NAME_None;

	/** 눈에서 SightSocket까지의 거리다(cm). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Sight", meta = (ClampMin = "0.0", Units = "cm"))
	float SightDistance = 10.0f;

	/**
	 * 1인칭 정조준 화면의 화각이다(도). 배율 조준경이면 작게 둔다(조준 화각 60°에서 4배 ≈ 16°).
	 * 0이면 캐릭터의 조준 화각 그대로다(확대 없음). 1인칭 총은 원래 화각으로 그리고, 감도는 확대만큼 낮춘다.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Sight", meta = (ClampMin = "0.0", ClampMax = "170.0", Units = "deg"))
	float AimFieldOfView = 0.0f;

	/**
	 * 1인칭 총을 그리는 화각이다(도). 작을수록 총·조준경이 화면에 크게 보인다. 0이면 플레이어의
	 * First Person Aim Component 값을 쓴다.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Sight", meta = (ClampMin = "0.0", ClampMax = "170.0", Units = "deg"))
	float FirstPersonFieldOfViewOverride = 0.0f;

	/**
	 * 정조준으로 들어갈 때(1인칭 전환) 속도다. 작을수록 느리다(배율 조준경 밸런스용). 0이면 플레이어의
	 * First Person Aim Component의 View Blend Speed를 쓴다. 정조준을 풀 때는 항상 플레이어 값이다.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Sight", meta = (ClampMin = "0.0"))
	float AimViewBlendSpeed = 0.0f;

	/** 정조준 중 쏠 때 화면 속 총을 뒤로 미는 거리다(cm, 정조준 §20 D). 0이면 밀지 않는다. 조준 방향·탄착은 바뀌지 않는다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Sight|Fire Kick", meta = (ClampMin = "0.0", Units = "cm"))
	float FireKickBack = 0.0f;

	/** 쏠 때 화면 속 총구를 드는 각도다(도). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Sight|Fire Kick", meta = (ClampMin = "0.0", ClampMax = "15.0", Units = "deg"))
	float FireKickPitch = 0.0f;

	/** 제자리로 돌아오는 빠르기다. 18이면 약 0.15초. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Sight|Fire Kick", meta = (ClampMin = "0.1"))
	float FireKickRecoverSpeed = 18.0f;

	/**
	 * 1인칭 정조준 중 조준점이 작은 8자로 흔들리는 크기다(도, 정조준 §15). 0이면 흔들리지 않는다.
	 * 조준 방향 자체가 흔들려 조준점과 탄착은 늘 같다. 배율 조준경 밸런스용.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Sight|Sway", meta = (ClampMin = "0.0", ClampMax = "5.0", Units = "deg"))
	float ScopeSwayAngle = 0.0f;

	/** 흔들림 속도다(라디안/초). 1.2면 좌우 한 번 오가는 데 약 5초다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Sight|Sway", meta = (ClampMin = "0.0", EditCondition = "ScopeSwayAngle > 0"))
	float ScopeSwaySpeed = 1.2f;

	/** 걷는 중에는 흔들림이 이 배수만큼 커진다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Sight|Sway", meta = (ClampMin = "1.0", EditCondition = "ScopeSwayAngle > 0"))
	float MovingSwayMultiplier = 2.0f;

	/**
	 * 정조준 중 달리기 키(Shift)를 누르고 있으면 숨을 참아 흔들림이 멈추는 최대 시간이다(초). 0이면 숨 참기가 없다.
	 * 다 쓰면 잠깐 더 흔들리고(Exhausted), 놓아 두면 Breath Recover Seconds에 걸쳐 다시 찬다.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Sight|Sway", meta = (ClampMin = "0.0", Units = "s", EditCondition = "ScopeSwayAngle > 0"))
	float HoldBreathSeconds = 0.0f;

	/** 숨이 0에서 가득 찰 때까지 걸리는 시간이다(초). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Sight|Sway", meta = (ClampMin = "0.1", Units = "s", EditCondition = "HoldBreathSeconds > 0"))
	float BreathRecoverSeconds = 5.0f;

	/** 숨을 다 쓴 뒤 이 시간 동안 흔들림이 Exhausted Sway Multiplier배가 된다(그동안은 다시 참을 수 없다). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Sight|Sway", meta = (ClampMin = "0.0", Units = "s", EditCondition = "HoldBreathSeconds > 0"))
	float ExhaustedSeconds = 1.5f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Sight|Sway", meta = (ClampMin = "1.0", EditCondition = "HoldBreathSeconds > 0"))
	float ExhaustedSwayMultiplier = 2.0f;

	/**
	 * 렌즈 속 배율이다(렌즈 속 화면, Picture-in-Picture). 0이면 쓰지 않는다. 쓰면 렌즈 원판에 확대한 장면을 그리고
	 * 렌즈 밖은 원래 배율로 둔다. 감도는 이 배율만큼 낮춘다.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Scope", meta = (ClampMin = "0.0", ClampMax = "16.0"))
	float ScopeMagnification = 0.0f;

	/** 확대 장면을 그릴 렌즈 원판이다(원점 = 렌즈 가운데, 면이 소켓 X축을 바라봄). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Scope")
	TSoftObjectPtr<UStaticMesh> ScopeLensMesh;

	/** 렌즈 원판을 붙일 1인칭 총의 소켓이다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Scope")
	FName ScopeLensSocketName = TEXT("ScopeLens");

	/** 렌즈 원판 재질이다. 텍스처 값 ScopeTexture로 확대 장면을 받는다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Scope")
	TSoftObjectPtr<UMaterialInterface> ScopeLensMaterial;

	/**
	 * 1인칭 화면에서 쏠 때 1인칭 총의 Muzzle 소켓에 띄우는 총구 화염이다. 1인칭 화면 동안 3인칭 총에 붙은
	 * 효과는 사수에게 숨긴다. 비우면 3인칭 화염을 그대로 둔다.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Sight")
	TSoftObjectPtr<class UNiagaraSystem> FirstPersonMuzzleFlash;

	/** 확대 장면 해상도(정사각형)다. 클수록 선명하고 무겁다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Scope", meta = (ClampMin = "64", ClampMax = "2048"))
	int32 ScopeTextureSize = 512;

	virtual bool Validate(FString& OutError) const override;

	/** 1인칭 조준에 필요한 애셋 경로다. 비운 선택 항목은 빠진다. */
	void GatherAssetPaths(TArray<FSoftObjectPath>& OutPaths) const;
};
