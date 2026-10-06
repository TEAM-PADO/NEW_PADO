#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "PDUISettings.generated.h"

class UInputMappingContext;
class UPDPrimaryLayoutWidget;

/** Project-wide UI setup, shown under Project Settings > Game > PADO UI. */
UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "PADO UI"))
class PADO_API UPDUISettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	virtual FName GetCategoryName() const override;

	/** Root layout created for every local player. */
	UPROPERTY(Config, EditAnywhere, Category = "Layout")
	TSoftClassPtr<UPDPrimaryLayoutWidget> PrimaryLayoutClass;

	/** Mapping context for UI actions such as confirm and back, added for every local player. */
	UPROPERTY(Config, EditAnywhere, Category = "Input")
	TSoftObjectPtr<UInputMappingContext> UIInputMapping;

	UPROPERTY(Config, EditAnywhere, Category = "Input")
	int32 UIInputMappingPriority = 1;
};
