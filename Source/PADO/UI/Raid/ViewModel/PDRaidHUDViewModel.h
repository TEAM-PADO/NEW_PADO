#pragma once

#include "CoreMinimal.h"
#include "UI/ViewModel/PDViewModelBase.h"
#include "UI/Raid/Struct/PDRaidHUDTypes.h"
#include "PDRaidHUDViewModel.generated.h"

class APDWorldItemActor;

/** 플레이어 공개 조회 API를 화면 자료로 바꾸며, 변경은 기존 서버 요청에 위임한다. */
UCLASS(BlueprintType)
class PADO_API UPDRaidHUDViewModel : public UPDViewModelBase
{
	GENERATED_BODY()
public:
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
	UPROPERTY(BlueprintReadOnly) FText Notice;

	/** 표시용 상태만 읽는다. 위젯은 0.1초마다, 탄종 확정은 요청 직전에 다시 읽는다. */
	void Refresh();
	void AdvanceUI(float DeltaSeconds);
	void ToggleExtractionList();
	void ToggleAmmoList();
	void CycleAmmo(int32 Direction);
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
	TWeakObjectPtr<APDWorldItemActor> LastHeldItem;
	UPROPERTY(Transient) TMap<TObjectPtr<APlayerState>, EPDRaidHUDMemberStatus> MemberOverrides;
	UPROPERTY(Transient) TArray<FPDRaidHUDMember> DepartedMembers;
	double RaidEndServerTime = -1.;
	float ExtractionFoldRemaining = 0.f;
	float NoticeRemaining = 0.f;
};
