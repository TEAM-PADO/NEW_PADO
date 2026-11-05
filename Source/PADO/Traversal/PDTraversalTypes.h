#pragma once
#include "CoreMinimal.h"
#include "Abilities/GameplayAbilityTargetTypes.h"
#include "Engine/NetSerialization.h"
#include "PDTraversalTypes.generated.h"
class UAnimMontage;
class UPrimitiveComponent;
class APDTraversalWindow;

UENUM(BlueprintType)
enum class EPDTraversalAction : uint8 { None, Vault, Hurdle, Mantle };

/** One durable execution snapshot. Targets precede montage playback, including on late join. */
USTRUCT(BlueprintType)
struct PADO_API FPDTraversalState
{
    GENERATED_BODY()
    UPROPERTY(BlueprintReadOnly) int32 Sequence = 0;
    UPROPERTY(BlueprintReadOnly) bool bActive = false;
    /** Retain the exit result when the server ends before the owner's montage. */
    UPROPERTY(BlueprintReadOnly) bool bCompleted = false;
    UPROPERTY(BlueprintReadOnly) EPDTraversalAction Action = EPDTraversalAction::None;
    UPROPERTY(BlueprintReadOnly) TObjectPtr<UAnimMontage> Montage;
    UPROPERTY() TObjectPtr<UPrimitiveComponent> Obstacle;
    UPROPERTY() TObjectPtr<APDTraversalWindow> Window;
    UPROPERTY() TArray<TObjectPtr<UPrimitiveComponent>> WindowFrameComponents;
    UPROPERTY() bool bExplicitWindow = false;
    UPROPERTY() bool bUsesFoldedClearance = false;
    UPROPERTY(BlueprintReadOnly) FVector FrontLedge = FVector::ZeroVector;
    UPROPERTY(BlueprintReadOnly) FVector BackLedge = FVector::ZeroVector;
    UPROPERTY(BlueprintReadOnly) FVector BackFloor = FVector::ZeroVector;
    UPROPERTY(BlueprintReadOnly) FVector FrontNormal = FVector::ZeroVector;
    UPROPERTY(BlueprintReadOnly) bool bHasBackLedge = false;
    UPROPERTY(BlueprintReadOnly) bool bHasBackFloor = false;
    UPROPERTY(BlueprintReadOnly) float Height = 0.f;
    UPROPERTY(BlueprintReadOnly) float Depth = 0.f;
    UPROPERTY(BlueprintReadOnly) float BackHeight = 0.f;
    UPROPERTY(BlueprintReadOnly) float StartTime = 0.f;
    UPROPERTY(BlueprintReadOnly) float PlayRate = 1.f;
    UPROPERTY() float ServerStartTime = 0.f;
};

/** Clients supply intent, never obstacle transforms or a trusted montage. */
USTRUCT()
struct PADO_API FPDTraversalTargetData : public FGameplayAbilityTargetData
{
    GENERATED_BODY()
    UPROPERTY() int32 Sequence = 0;
    UPROPERTY() FVector_NetQuantizeNormal Direction = FVector::ForwardVector;
    virtual UScriptStruct* GetScriptStruct() const override { return StaticStruct(); }
    bool NetSerialize(FArchive& Ar, UPackageMap* Map, bool& bOutSuccess)
    {
        Ar << Sequence;
        Direction.NetSerialize(Ar, Map, bOutSuccess);
        bOutSuccess = bOutSuccess && Sequence > 0 && !Direction.ContainsNaN();
        return true;
    }
};
template<> struct TStructOpsTypeTraits<FPDTraversalTargetData> : TStructOpsTypeTraitsBase2<FPDTraversalTargetData>
{ enum { WithNetSerializer = true, WithCopy = true }; };
