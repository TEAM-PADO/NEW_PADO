#pragma once

#include "CoreMinimal.h"
#include "PADO/Character/PDCharacterBase.h"
#include "PDAICharacterBase.generated.h"

class UPDAbilitySystemComponent;
class UPDHealthAttributeSet;
class UPDMovementAttributeSet;

/** PlayerState가 없는 AI 캐릭터의 ASC와 Attribute를 소유한다. */
UCLASS(Abstract)
class PADO_API APDAICharacterBase : public APDCharacterBase
{
	GENERATED_BODY()

public:
	APDAICharacterBase(const FObjectInitializer& ObjectInitializer);

protected:
	virtual void BeginPlay() override;
	virtual void PossessedBy(AController* NewController) override;

private:
	void InitializeOwnedAbilitySystem();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "PADO|Ability", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UPDAbilitySystemComponent> OwnedAbilitySystem;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "PADO|Health", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UPDHealthAttributeSet> HealthAttributes;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "PADO|Movement", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UPDMovementAttributeSet> MovementAttributes;
};
