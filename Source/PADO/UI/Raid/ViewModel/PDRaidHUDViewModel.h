#pragma once

#include "CoreMinimal.h"
#include "UI/ViewModel/PDViewModelBase.h"
#include "UI/Raid/Struct/PDRaidHUDTypes.h"
#include "UI/Combat/Enum/PDHitMarkerKind.h"
#include "InputCoreTypes.h"
#include "PDRaidHUDViewModel.generated.h"

class APDWorldItemActor;
class UInputAction;

/** 플레이어 공개 조회 API를 화면 자료로 바꾸며, 변경은 기존 서버 요청에 위임한다. */
UCLASS(BlueprintType)
class PADO_API UPDRaidHUDViewModel : public UPDViewModelBase
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintReadOnly) TObjectPtr<APlayerState> SelfPlayerState;
	UPROPERTY(BlueprintReadOnly) FText SelfName;
	UPROPERTY(BlueprintReadOnly) EPDRaidHUDMemberStatus SelfStatus = EPDRaidHUDMemberStatus::Unknown;
	UPROPERTY(BlueprintReadOnly, FieldNotify) float Health = 0.f;
	UPROPERTY(BlueprintReadOnly, FieldNotify) float MaxHealth = 0.f;
	UPROPERTY(BlueprintReadOnly, FieldNotify) int32 LoadedAmmo = 0;
	UPROPERTY(BlueprintReadOnly, FieldNotify) int32 ReserveAmmo = 0;
	UPROPERTY(BlueprintReadOnly, FieldNotify) int32 SelectedWeapon = INDEX_NONE;
	UPROPERTY(BlueprintReadOnly, FieldNotify) int32 SelectedQuickslot = INDEX_NONE;
	UPROPERTY(BlueprintReadOnly, FieldNotify) bool bReloading = false;
	UPROPERTY(BlueprintReadOnly) bool bHasMagazine = false;
	UPROPERTY(BlueprintReadOnly) TArray<FPDRaidHUDMember> Members;
	UPROPERTY(BlueprintReadOnly) TArray<FPDRaidHUDItem> Weapons;
	UPROPERTY(BlueprintReadOnly) TArray<FPDRaidHUDItem> Quickslots;
	UPROPERTY(BlueprintReadOnly) TArray<FPDRaidHUDItem> AmmoChoices;
	UPROPERTY(BlueprintReadOnly) TArray<FPDRaidHUDExtraction> Extractions;
	UPROPERTY(BlueprintReadOnly) FName SelectedExtraction;
	UPROPERTY(BlueprintReadOnly) bool bExtractionListOpen = false;
	UPROPERTY(BlueprintReadOnly) bool bAmmoListOpen = false;
	UPROPERTY(BlueprintReadOnly) FGameplayTag CandidateAmmo;
	UPROPERTY(BlueprintReadOnly) FGameplayTag LoadedAmmoId;
	/** 예비탄 표시 기준. 장전 이력이 없으면 기존 R 재장전 판정의 탄종을 읽는다. */
	UPROPERTY(BlueprintReadOnly) FGameplayTag ReserveAmmoId;
	UPROPERTY(BlueprintReadOnly) FText Notice;
	/** 본인 기절 상태. 기절 체력은 체력 속성과 따로 줄어든다. */
	UPROPERTY(BlueprintReadOnly, FieldNotify) bool bDowned = false;
	UPROPERTY(BlueprintReadOnly) float DownedHealth = 0.f;
	UPROPERTY(BlueprintReadOnly) float MaxDownedHealth = 0.f;
	UPROPERTY(BlueprintReadOnly) bool bBeingRevived = false;
	/** 소생받지 못하면 사망까지 남은 초다. 소생 중이거나 알 수 없으면 음수다. */
	UPROPERTY(BlueprintReadOnly) float DownedSeconds = -1.f;
	/** 회복·소생·아이템 사용·재장전처럼 시간이 걸리는 행동. HUD가 맵마다 다시 만들어지므로 맵 이동 뒤에도 보인다. */
	UPROPERTY(BlueprintReadOnly, FieldNotify) bool bTimedAction = false;
	UPROPERTY(BlueprintReadOnly) float TimedActionRemaining = 0.f;
	UPROPERTY(BlueprintReadOnly) float TimedActionDuration = 0.f;
	UPROPERTY(BlueprintReadOnly) FText TimedActionLabel;
	/** 게이지가 내가 소생받는 진행이다. 체력 컴포넌트의 복제된 소생 시작 시각과 서버 공통 시간으로 계산한다. */
	UPROPERTY(BlueprintReadOnly) bool bTimedActionIsBeingRevived = false;
	/** 동료에게도 쓸 수 있는 아이템(회복품 등)을 들었다. 조준점 아래에 자신·동료 사용 키를 안내한다. */
	UPROPERTY(BlueprintReadOnly) bool bShowUseHints = false;
	UPROPERTY(BlueprintReadOnly) FKey SelfUseKey;
	UPROPERTY(BlueprintReadOnly) FKey TeammateUseKey;
	/** Actual interaction target, using the same selection and permission checks as E. */
	UPROPERTY(BlueprintReadOnly) bool bShowRevivePrompt = false;
	UPROPERTY(BlueprintReadOnly) FText ReviveTargetName;
	UPROPERTY(BlueprintReadOnly) FKey ReviveInteractKey;
	/** 탈출구 안에서 서버가 탈출 완료를 기다리는 중이다. 남은 시간은 서버 공통 시각으로 계산한다. */
	UPROPERTY(BlueprintReadOnly, FieldNotify) bool bExtracting = false;
	UPROPERTY(BlueprintReadOnly) float ExtractionRemaining = 0.f;
	UPROPERTY(BlueprintReadOnly) float ExtractionDuration = 0.f;

	/** 무기 HUD 위 키 안내(지도·플래시라이트 등)다. 키는 입력 설정에서 실제로 묶인 키다. */
	UPROPERTY(BlueprintReadOnly) TArray<FPDRaidHUDKeyHint> KeyHints;

	/** 숨 참기(정조준 중 달리기 키)를 쓸 수 있는 조준 상태인지다. 게이지는 이때만 보인다. */
	UPROPERTY(BlueprintReadOnly) bool bShowBreath = false;
	UPROPERTY(BlueprintReadOnly) bool bHoldingBreath = false;
	/** 숨을 다 써서 잠깐 다시 참을 수 없는 동안이다. */
	UPROPERTY(BlueprintReadOnly) bool bBreathExhausted = false;
	/** 남은 숨(0~1)이다. */
	UPROPERTY(BlueprintReadOnly) float BreathLeft = 1.f;
	UPROPERTY(BlueprintReadOnly) FKey BreathKey;

	/** 표시용 상태만 읽는다. 위젯은 0.1초마다, 탄종 확정은 요청 직전에 다시 읽는다. */
	void Refresh();
	/** 숨 참기 게이지는 매 프레임 읽는다. */
	void RefreshBreath();
	struct FReticle
	{
		float DisplayHalfAngleDegrees = 0.f;
		bool bCircular = false;
		bool bUseReferenceFOV = false;
		/** 조준경으로 1인칭 정조준 중처럼 십자선을 아예 그리지 않는다. */
		bool bHidden = false;
		/** 지금 쏘면 탄이 십자선이 가리키는 곳에 닿기 전에 엄폐물에 막힌다. 견착처럼 총구에서 쏘는 조준 단계에서만 참이다. */
		bool bShotObstructed = false;
		/** 탄이 막히는 곳이다. bShotObstructed일 때만 쓴다. */
		FVector ShotObstructionLocation = FVector::ZeroVector;
		/** 플레이어에서 막히는 곳까지의 거리(cm)다. bShotObstructed일 때만 쓴다. */
		float ShotObstructionDistance = 0.f;
	};

	/** 장착 무기의 탄 퍼짐과 조준 상태를 HUD 표시 값으로 변환한다. */
	FReticle GetReticle() const;
	/** 매 프레임 엔진의 실제 시간 행동 시계를 읽는다. 완료/취소를 UI가 예측하지 않는다. */
	void RefreshTimedAction();
	void RefreshRevivePrompt();
	/** 매 프레임 레이드 GameState의 내 탈출 상태를 읽는다. 완료·취소는 서버 상태가 바뀔 때만 반영한다. */
	void RefreshExtraction();
	/**
	 * 서버가 확정한 명중입니다. 피해 숫자는 설정 "피해 숫자 표시"가 켜져 있을 때만 쌓입니다.
	 * bKilled는 이 명중으로 대상의 체력이 0이 됐다는 뜻이며 대상마다 한 번만 옵니다.
	 * bExplosion은 투사체 폭발(수류탄) 피해라는 뜻입니다.
	 */
	UFUNCTION(BlueprintCallable, Category = "PADO|UI|Combat")
	void NotifyConfirmedHit(EPDHitMarkerKind Kind, float Damage, FVector WorldLocation, bool bKilled = false, bool bExplosion = false);
	FSimpleMulticastDelegate OnConfirmedHit;
	/** Presentation countdown started by the listening HUD using its authored settings. */
	float HitFeedbackRemaining = 0.f;
	EPDHitMarkerKind HitMarkerKind = EPDHitMarkerKind::Penetrated;
	/** 마지막 확정 명중이 처치였는가입니다. 처치 표시는 이 값을 읽어 그립니다. */
	bool bLastConfirmedHitKilled = false;
	/** 마지막 확정 명중이 투사체 폭발(수류탄) 피해였는가입니다. */
	bool bLastConfirmedHitExplosion = false;

	struct FDamageNumber
	{
		FVector WorldLocation = FVector::ZeroVector;
		float Damage = 0.f;
		EPDHitMarkerKind Kind = EPDHitMarkerKind::Penetrated;
		float Remaining = 0.f;
		float Duration = .8f;
	};
	/** 피해 숫자가 떠 있는 시간(초)과 한 번에 남기는 최대 개수입니다. 시험값입니다. */
	static constexpr float DamageNumberSeconds = .8f;
	/** Presentation supplied by the owning HUD. Does not affect damage or replication. */
	float DamageNumberDuration = DamageNumberSeconds;
	static constexpr int32 MaxDamageNumbers = 16;
	TArray<FDamageNumber> DamageNumbers;
	void AdvanceUI(float DeltaSeconds);
	void ToggleExtractionList();
	void ToggleAmmoList();
	void CycleAmmo(int32 Direction);
	/** 목록 없이 지금 탄종 다음의 가진 탄종으로 바로 재장전을 요청한다. 탄종 키를 짧게 눌렀을 때다. */
	void QuickSwitchAmmo();
	bool CancelLists();
	const FPDRaidHUDExtraction* GetSelectedExtraction() const;
	float GetCameraYaw() const;
	int32 GetRemainingSeconds() const;
	bool HasRaidClock() const { return RaidEndServerTime >= 0.; }
	static FText Text(FName Key);
	static int32 FindNearestExtraction(const TArray<FPDRaidHUDExtraction>& Points, const FVector& Origin);

	/** 누락된 서버 API 연결 지점. 화면이 레이드 시간·탈출 판정을 만들지 않는다. */
	UFUNCTION(BlueprintCallable, Category = "PADO|UI|Raid")
	void SetRaidEndServerTime(double EndTime) { RaidEndServerTime = EndTime; }
	UFUNCTION(BlueprintCallable, Category = "PADO|UI|Raid")
	void SetExtractionPoints(const TArray<FPDRaidHUDExtraction>& Points);
	UFUNCTION(BlueprintCallable, Category = "PADO|UI|Raid")
	void SetMemberStatus(APlayerState* Player, EPDRaidHUDMemberStatus Status);

protected:
	virtual void OnWorldChanged() override;
	virtual void OnPlayerControllerChanged(APlayerController* NewPlayerController) override { OnWorldChanged(); }
private:
	FPDRaidHUDItem MakeItem(FGameplayTag Id, int32 Count) const;
	/** 입력에 매핑된 첫 키보드·마우스 키다. 설정이 비면 기본 입력 경로를, 매핑이 없으면 Fallback을 쓴다. */
	FKey FindActionKey(const TSoftObjectPtr<UInputAction>& Configured, const TCHAR* DefaultPath, const FKey& Fallback) const;
	TWeakObjectPtr<APDWorldItemActor> LastHeldItem;
	/** 짧게 눌러 마지막으로 요청한 탄종이다. 재장전 중 다시 누르면 장전된 탄종이 아니라 이것의 다음으로 넘긴다. */
	FGameplayTag QuickSwitchTarget;
	UPROPERTY(Transient) TMap<TObjectPtr<APlayerState>, EPDRaidHUDMemberStatus> MemberOverrides;
	UPROPERTY(Transient) TArray<FPDRaidHUDMember> DepartedMembers;
	/** 지난 갱신에서 레이드 명단에 있던 동료다. 명단에서 사라지면 마지막 이름으로 칸을 남긴다. */
	UPROPERTY(Transient) TArray<FPDRaidHUDMember> LastRaidMembers;
	double RaidEndServerTime = -1.;
	float ExtractionFoldRemaining = 0.f;
	float NoticeRemaining = 0.f;
};
