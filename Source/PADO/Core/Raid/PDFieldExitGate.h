#pragma once

#include "CoreMinimal.h"
#include "Core/Raid/PDRaidExtractionPoint.h"
#include "Interaction/Interface/PDInteractable.h"
#include "PDFieldExitGate.generated.h"

class UAudioComponent;
class USceneComponent;
class USoundAttenuation;
class USoundBase;
class UStaticMeshComponent;

/** 탈출구 콘솔을 누른 뒤의 단계다. 가동 전은 Idle, 열림이 끝나 문이 닫히는 동안은 Closing이다. */
enum class EPDFieldExitPhase : uint8
{
	Idle,
	Charging,
	Open,
	Closing
};

/** HUD가 보여 줄 탈출구 상태다. Remaining·Duration은 충전·열림 단계의 남은 시간과 전체 시간(초)이다. */
struct FPDFieldExitStatus
{
	EPDFieldExitPhase Phase = EPDFieldExitPhase::Idle;
	float Remaining = 0.f;
	float Duration = 0.f;
};

/** A field gate admits a player to the raid's usual extraction pipeline after an open traversal. */
UCLASS(Blueprintable)
class PADO_API APDFieldExitGate : public APDRaidExtractionPoint, public IPDInteractable
{
	GENERATED_BODY()

public:
	APDFieldExitGate();
	virtual void Tick(float DeltaSeconds) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual bool CanInteract_Implementation(const FPDInteractionContextStruct& Context) const override;
	virtual bool Interact_Implementation(const FPDInteractionContextStruct& Context) override;

	UFUNCTION(BlueprintPure, Category = "PADO|Field Exit")
	bool IsGateOpen() const;

	/** 복제된 가동 시각과 서버 시간으로 지금 단계를 계산한다. 클라이언트에서도 같은 값을 얻는다. */
	FPDFieldExitStatus GetStatus() const;

	FVector GetConsolePromptLocation() const;

	/** 실제 가동 없이 연출 포즈만 보여 준다. 메인 메뉴처럼 탈출 판정이 없는 곳에서 쓴다.
	 *  Seconds는 기본 5초 연출 기준 시간이며 램프 충전 완료(4.3초)에서 멈춰 전송면은 열지 않는다.
	 *  램프는 시간과 따로 LampCharge(0~1)로 채운다. */
	UFUNCTION(BlueprintCallable, Category = "PADO|Field Exit")
	void ApplyPreviewPose(float Seconds, float LampCharge);

	/** 미리보기 포즈가 멈추는 시간(램프 충전 완료)이다. */
	static float GetPreviewPoseEndTime();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "PADO|Field Exit") TObjectPtr<UStaticMeshComponent> Housing;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "PADO|Field Exit") TObjectPtr<UStaticMeshComponent> Rotor;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "PADO|Field Exit") TObjectPtr<UStaticMeshComponent> LockA;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "PADO|Field Exit") TObjectPtr<UStaticMeshComponent> LockB;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "PADO|Field Exit") TObjectPtr<UStaticMeshComponent> LockC;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "PADO|Field Exit") TObjectPtr<UStaticMeshComponent> ConsoleHousing;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "PADO|Field Exit") TObjectPtr<UStaticMeshComponent> PushCap;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "PADO|Field Exit") TObjectPtr<UStaticMeshComponent> PowerSupply;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "PADO|Field Exit") TObjectPtr<UStaticMeshComponent> Emitters;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "PADO|Field Exit") TObjectPtr<UStaticMeshComponent> TransferSurface;

	/** Seconds from pressing the console to opening the passage. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "PADO|Field Exit", meta = (ClampMin = "0.1", Units = "s"))
	float ActivationDuration = 5.f;

	UPROPERTY(EditDefaultsOnly, Category = "PADO|Field Exit", meta = (ClampMin = "1.0", Units = "s"))
	float OpenDuration = 15.f;

	UPROPERTY(EditDefaultsOnly, Category = "PADO|Field Exit", meta = (ClampMin = "25.0", Units = "cm"))
	float ApertureRadius = 192.1f;

	UPROPERTY(EditDefaultsOnly, Category = "PADO|Field Exit", meta = (Units = "cm"))
	FVector ButtonTravel = FVector(0., -1.35688, -.84787);

	/** 콘솔을 누른 순간 콘솔에서 낸다. 각 머신이 가동 시각 복제로 재생한다. */
	UPROPERTY(EditDefaultsOnly, Category = "PADO|Field Exit|Sound")
	TObjectPtr<USoundBase> ConsolePressSound;

	/** 충전하는 동안 문에서 낸다. 램프 충전이 끝나는 시점에 페이드아웃한다. */
	UPROPERTY(EditDefaultsOnly, Category = "PADO|Field Exit|Sound")
	TObjectPtr<USoundBase> ChargingSound;

	/** 충전이 끝나 전송면이 열리기 시작할 때 문에서 낸다. */
	UPROPERTY(EditDefaultsOnly, Category = "PADO|Field Exit|Sound")
	TObjectPtr<USoundBase> ChargeCompleteSound;

	/** 비우면 아래 반경으로 만든 선형 구 감쇠를 쓴다. */
	UPROPERTY(EditDefaultsOnly, Category = "PADO|Field Exit|Sound")
	TObjectPtr<USoundAttenuation> SoundAttenuation;

	UPROPERTY(EditDefaultsOnly, Category = "PADO|Field Exit|Sound", meta = (ClampMin = "0.0", Units = "cm"))
	float SoundInnerRadius = 500.f;

	UPROPERTY(EditDefaultsOnly, Category = "PADO|Field Exit|Sound", meta = (ClampMin = "1.0", Units = "cm"))
	float SoundFalloffDistance = 4000.f;

	UPROPERTY(EditDefaultsOnly, Category = "PADO|Field Exit|Sound", meta = (ClampMin = "0.0", Units = "s"))
	float ChargingFadeOutSeconds = .4f;

protected:
	virtual void BeginPlay() override;
	virtual bool TracksPlayersOnOverlap() const override { return false; }

private:
	UFUNCTION()
	void OnRep_ActivationTime();
	void UpdateMechanism(float Seconds, bool bClosing);
	void DetectTraversals();
	bool CanUseConsole(const FPDInteractionContextStruct& Context) const;
	float GetActivationDuration() const;

	UPROPERTY()
	TObjectPtr<USceneComponent> GateRoot;

	UPROPERTY(ReplicatedUsing = OnRep_ActivationTime)
	double ActivationTime = -1.0;

	/** 이 머신이 소리를 맞춘 가동 시각. 새 가동이면 처음부터, 늦게 받았으면 지난 소리는 건너뛴다. */
	void UpdateSounds(double Age, double Duration);
	void StopChargingSound(float FadeSeconds);
	USoundAttenuation* GetSoundAttenuation();
	double SoundActivationTime = -1.0;
	bool bChargingSoundStopped = false;
	bool bChargeCompletePlayed = false;
	UPROPERTY(Transient)
	TObjectPtr<UAudioComponent> ChargingAudio;
	UPROPERTY(Transient)
	TObjectPtr<USoundAttenuation> DefaultSoundAttenuation;

	FQuat RotorRest = FQuat::Identity;
	FVector ButtonRest = FVector::ZeroVector;
	FVector LockRest[3];
	TMap<TWeakObjectPtr<APawn>, FVector> PreviousPositions;

	friend class FPDFieldExitGateTest;
};
