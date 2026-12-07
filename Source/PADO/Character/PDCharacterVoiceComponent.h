// 포함 기능
// - 캐릭터의 목소리·몸 소리: 피격 신음, 기절, 부활, 사망, (AI) 첫 발견 외침
// - 피격: 서버가 체력 피해(UPDHealthAttributeSet::OnDamaged)를 받으면 쿨다운을 보고 Unreliable Multicast로 같은 번호를 재생한다
// - 기절·부활·사망: 각 머신이 생명 상태 변화(OnLifeStateChanged, 클라이언트는 OnRep)로 직접 재생한다
// - 발견: 서버 판단이 PlaySpotted를 부르면 자기 쿨다운과 근처 동료의 최근 외침을 보고 Multicast로 재생한다
// - 행동 소리: 서버 전용 행동(회복품 사용)이 시작·중단 때 PlayActionSound/StopActionSound로 모든 화면에 낸다
// - 소리 목록은 주인 클래스 생성자(플레이어·약탈자)가 기본값을 넣고, BP에서 바꿀 수 있다
#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "PADO/Character/Enum/PDLifeState.h"
#include "PDCharacterVoiceComponent.generated.h"

class UAudioComponent;
class UPDHealthAttributeSet;
class USoundAttenuation;
class USoundBase;
struct FPDDamageEvent;

UCLASS(ClassGroup = (PD), meta = (BlueprintSpawnableComponent))
class PADO_API UPDCharacterVoiceComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UPDCharacterVoiceComponent();

	/**
	 * 서버에서 부른다. 표적을 처음 발견한 외침을 시도한다. 살아 있지 않거나, 자기 쿨다운 중이거나,
	 * SpottedShareRadius 안의 다른 캐릭터가 SpottedShareSeconds 안에 외쳤으면 내지 않는다. 냈으면 true다.
	 */
	bool PlaySpotted();

	/**
	 * 서버에서 부른다. 행동 소리(회복품 사용 등)를 모든 화면의 몸 위치에서 낸다. 이전 행동 소리는 끊는다.
	 * StopActionSound는 행동이 중간에 끊겼을 때 그 소리를 멈춘다.
	 */
	void PlayActionSound(USoundBase* Sound);
	void StopActionSound();

	/** 체력이 깎였지만 살아 있을 때. 무작위로 하나를 고른다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "PADO|Voice")
	TArray<TObjectPtr<USoundBase>> PainSounds;

	/** 사망하는 순간. 진행 중인 신음을 끊고 낸다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "PADO|Voice")
	TArray<TObjectPtr<USoundBase>> DeathSounds;

	/** 기절(빈사)에 들어가는 순간. 목소리와 따로 겹쳐 낸다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "PADO|Voice")
	TArray<TObjectPtr<USoundBase>> DownedSounds;

	/** 기절에서 살아나는 순간(소생 완료). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "PADO|Voice")
	TArray<TObjectPtr<USoundBase>> RevivedSounds;

	/** AI가 표적을 처음 발견했을 때의 외침. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "PADO|Voice")
	TArray<TObjectPtr<USoundBase>> SpottedSounds;

	/** 신음 사이의 최소 간격. 연사·산탄이 신음을 덮어쓰지 않게 한다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "PADO|Voice", meta = (ClampMin = "0.0", Units = "s"))
	float PainCooldown = 1.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "PADO|Voice", meta = (ClampMin = "0.0", Units = "s"))
	float SpottedCooldown = 10.0f;

	/** 이 거리 안의 다른 캐릭터가 최근에 외쳤으면 외치지 않는다(무리가 한꺼번에 외치지 않게). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "PADO|Voice", meta = (ClampMin = "0.0", Units = "cm"))
	float SpottedShareRadius = 2000.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "PADO|Voice", meta = (ClampMin = "0.0", Units = "s"))
	float SpottedShareSeconds = 4.0f;

	/** 비우면 아래 반경으로 만든 선형 구 감쇠를 쓴다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "PADO|Voice")
	TObjectPtr<USoundAttenuation> Attenuation;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "PADO|Voice", meta = (ClampMin = "0.0", Units = "cm"))
	float InnerRadius = 300.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "PADO|Voice", meta = (ClampMin = "1.0", Units = "cm"))
	float FalloffDistance = 2500.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "PADO|Voice", meta = (ClampMin = "0.0"))
	float VolumeMultiplier = 1.0f;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	UFUNCTION()
	void HandleLifeStateChanged(EPDLifeState PreviousState, EPDLifeState NewState);
	void HandleDamaged(const FPDDamageEvent& Event);
	/** 서버. 플레이어 ASC는 PlayerState에 있어 늦게 붙거나 바뀔 수 있으므로 주기적으로 맞춘다. */
	void RefreshDamageBinding();
	void UnbindDamage();

	UFUNCTION(NetMulticast, Unreliable)
	void MulticastPlayPain(uint8 Index);
	UFUNCTION(NetMulticast, Unreliable)
	void MulticastPlaySpotted(uint8 Index);
	UFUNCTION(NetMulticast, Unreliable)
	void MulticastPlayActionSound(USoundBase* Sound);
	UFUNCTION(NetMulticast, Unreliable)
	void MulticastStopActionSound();
	/** 사운드를 몸에 붙여 내고 오디오 컴포넌트를 돌려준다. */
	UAudioComponent* SpawnAttached(USoundBase* Sound);

	/** bVoice면 진행 중인 목소리를 끊고 같은 채널로 낸다. 몸 소리(기절·부활)는 따로 낸다. */
	void PlayLocal(USoundBase* Sound, bool bVoice);
	bool IsOwnerAlive() const;
	static int32 PickIndex(const TArray<TObjectPtr<USoundBase>>& Sounds);

	UPROPERTY(Transient)
	TObjectPtr<UAudioComponent> VoiceAudio;
	UPROPERTY(Transient)
	TObjectPtr<UAudioComponent> ActionAudio;
	UPROPERTY(Transient)
	TObjectPtr<USoundAttenuation> DefaultAttenuation;

	TWeakObjectPtr<const UPDHealthAttributeSet> BoundHealthSet;
	FDelegateHandle DamagedHandle;
	FTimerHandle BindTimerHandle;
	float NextPainTime = 0.0f;
	float NextSpottedTime = 0.0f;
	/** 서버 월드 시각. 다른 캐릭터의 PlaySpotted가 근처 외침을 확인할 때 읽는다. */
	float LastSpottedTime = -1.0f;
	float BeginPlayTime = 0.0f;
};
