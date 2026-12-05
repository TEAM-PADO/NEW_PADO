#pragma once

#include "CoreMinimal.h"
#include "Core/Raid/PDRaidExtractionPoint.h"
#include "Interaction/Interface/PDInteractable.h"
#include "PDFieldExitGate.generated.h"

class USceneComponent;
class UStaticMeshComponent;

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

	FQuat RotorRest = FQuat::Identity;
	FVector ButtonRest = FVector::ZeroVector;
	FVector LockRest[3];
	TMap<TWeakObjectPtr<APawn>, FVector> PreviousPositions;

	friend class FPDFieldExitGateTest;
};
