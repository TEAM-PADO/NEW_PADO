// 포함 기능
// - 공원의 사냥꾼. 보스 공통 기반의 인원별 체력·피해 참여·사망·레이드 종료 처리 상속
// - 시작 인원 1~4명 최대 체력 1600/2720/3840/4960, 귀환 완료 후에도 남은 체력 유지
// - 레벨에 배치한 공원 구역 참조와 시작 위치·방향(대기·귀환 기준)
// - 전용 AIController 연결
// - 덫 투척 후보(레벨 배치 액터 목록)와 덫 관리 컴포넌트. 사망·귀환 완료·레이드 종료 시 덫·속박·덫 반응 사격 정리
// - 이벤트별 대사(조우·재발견·수색·포기·조준·덫·쓰러뜨림·피격·사망). 서버가 고르고 모든 클라이언트에서 헌터에 붙여 재생
#pragma once

#include "CoreMinimal.h"
#include "PADO/AI/Boss/PDBossCharacterBase.h"
#include "AbilitySystem/Interface/PDAimStateProvider.h"
#include "PDHunter.generated.h"

class APDBossArena;
class UPDAIEquipmentComponent;
class UPDHunterCombatComponent;
class UPDHunterTrapComponent;
class UPDAIWeaponControlComponent;
class UAudioComponent;
class USoundAttenuation;
class USoundBase;

/** 헌터 대사를 내는 순간. 판단은 모두 서버(컨트롤러·전투·덫)에서 한다. */
UENUM(BlueprintType)
enum class EPDHunterVoice : uint8
{
	/** 대기·귀환 중 교전 시작 */
	Engage,
	/** 수색 중 표적 재발견 */
	Reacquire,
	/** 표적을 놓쳐 수색 시작 */
	Search,
	/** 수색을 끝내고 귀환 시작 */
	GiveUp,
	/** 저격 조준 고정(경고음과 함께) */
	Lock,
	/** 덫을 놓는 순간 */
	TrapThrow,
	/** 덫이 플레이어를 붙잡음 */
	TrapCatch,
	/** 쫓던 표적이 기절·사망(탈출·접속 종료 제외) */
	TargetDown,
	/** 유효 피격 */
	Hit,
	/** 헌터 사망 */
	Death,
	/** 저격 뒤 표적에게 돌진 시작 */
	Charge
};

USTRUCT(BlueprintType)
struct FPDHunterVoiceSet
{
	GENERATED_BODY()

	/** 여러 개면 무작위로 하나를 낸다. 비어 있으면 이 순간에는 말하지 않는다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Voice")
	TArray<TObjectPtr<USoundBase>> Sounds;

	/** 같은 순간의 대사를 다시 낼 수 있기까지의 시간. 대사 공통 간격과 별개로 센다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Voice", meta=(ClampMin="0.0", Units="s"))
	float Cooldown = 0.0f;
};

UCLASS()
class PADO_API APDHunter : public APDBossCharacterBase, public IPDAimStateProvider
{
	GENERATED_BODY()

public:
	explicit APDHunter(const FObjectInitializer& ObjectInitializer);
	UFUNCTION(BlueprintPure, Category="PADO|Boss|Hunter")
	UPDHunterCombatComponent* GetCombatComponent() const { return Combat; }
	UFUNCTION(BlueprintPure, Category="PADO|Boss|Hunter")
	UPDHunterTrapComponent* GetTrapComponent() const { return Traps; }
	virtual EPDAimState GetAimState() const override;


	UFUNCTION(BlueprintPure, Category="PADO|Boss|Hunter|Equipment")
	UPDAIEquipmentComponent* GetAIEquipmentComponent() const { return AIEquipment; }

	/** 공원 구역이 지정되지 않았으면 어느 위치도 공원 안으로 보지 않는다(BeginPlay에서 경고). */
	UFUNCTION(BlueprintPure, Category="PADO|Boss|Hunter")
	bool IsInsidePark(const FVector& Location) const;

	UFUNCTION(BlueprintPure, Category="PADO|Boss|Hunter")
	FVector GetHomeLocation() const { return HomeLocation; }

	FRotator GetHomeRotation() const { return HomeRotation; }

	/**
	 * 서버에서 부른다. 대사 공통 간격(앞 대사 길이 + VoiceMinGapSeconds)과 순간별 쿨다운을 통과하면
	 * 모든 클라이언트에서 헌터에 붙여 재생한다. 사망 대사는 공통 간격을 무시하고 앞 대사를 끊는다.
	 */
	bool PlayVoice(EPDHunterVoice Voice);

protected:
#if WITH_DEV_AUTOMATION_TESTS
	friend class FPDHunterBehaviorTest;
	friend class FPDHunterSightBoundaryTest;
	friend class FPDHunterMoveRecoveryTest;
	friend class FPDHunterStateTreeTransitionTest;
	friend class FPDHunterTargetPriorityTest;
	friend class FPDHunterSearchSweepTest;
	friend class FPDHunterChargeTest;
	friend class FPDHunterHitAwarenessTest;
#endif
	virtual void BeginPlay() override;
	virtual void PossessedBy(AController* NewController) override;
	virtual void StopBossActions_Implementation() override;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="PADO|Boss|Hunter") TObjectPtr<UPDHunterCombatComponent> Combat;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="PADO|Boss|Hunter") TObjectPtr<UPDAIWeaponControlComponent> WeaponControl;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="PADO|Boss|Hunter") TObjectPtr<UPDHunterTrapComponent> Traps;

	/** 공용 인벤토리에 무기·방어구·시작 물품 프리셋을 적용한다. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="PADO|Boss|Hunter|Equipment")
	TObjectPtr<UPDAIEquipmentComponent> AIEquipment;

	/** 레벨에 배치한 공원 구역. 전투 전 발견 판정과 대기 중 순찰 범위에 쓴다. 전투 중 추격은 공원 밖까지 이어진다. */
	UPROPERTY(EditInstanceOnly, BlueprintReadOnly, Category="PADO|Boss|Hunter")
	TObjectPtr<APDBossArena> Park;

	/** 순간별 대사. 확정 파일은 BP에서 지정한다(Selected/VO_Hunter_*). */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Hunter|Voice")
	TMap<EPDHunterVoice, FPDHunterVoiceSet> VoiceLines;

	/** 앞 대사가 끝난 뒤 다음 대사까지 최소 간격. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Hunter|Voice", meta=(ClampMin="0.0", Units="s"))
	float VoiceMinGapSeconds = 3.0f;

	/** 비워 두면 VoiceInnerRadius·VoiceFalloffDistance로 만든 구형 감쇠를 쓴다. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Hunter|Voice")
	TObjectPtr<USoundAttenuation> VoiceAttenuation;

	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Hunter|Voice", meta=(ClampMin="0.0", Units="cm"))
	float VoiceInnerRadius = 800.0f;

	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Hunter|Voice", meta=(ClampMin="1.0", Units="cm"))
	float VoiceFalloffDistance = 4000.0f;


private:
	UFUNCTION(NetMulticast, Reliable)
	void MulticastPlayVoice(EPDHunterVoice Voice, uint8 Index);

	/** 지금 말하는 대사. 사망 대사가 끊을 때만 쓴다. */
	UPROPERTY(Transient)
	TObjectPtr<UAudioComponent> VoiceAudio;
	UPROPERTY(Transient)
	TObjectPtr<USoundAttenuation> DefaultVoiceAttenuation;
	float NextVoiceTime = 0.0f;
	TMap<EPDHunterVoice, float> NextVoiceTimeByLine;

	FVector HomeLocation = FVector::ZeroVector;
	FRotator HomeRotation = FRotator::ZeroRotator;
};
