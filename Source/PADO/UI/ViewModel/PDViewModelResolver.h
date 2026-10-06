#pragma once

#include "CoreMinimal.h"
#include "View/MVVMViewModelContextResolver.h"
#include "PDViewModelResolver.generated.h"

/**
 * Viewmodel resolver for PADO widgets: returns the owning local player's shared instance from UPDUISubsystem,
 * so every widget of that player binds to the same viewmodel.
 */
UCLASS(meta = (DisplayName = "PADO Viewmodel Resolver"))
class PADO_API UPDViewModelResolver : public UMVVMViewModelContextResolver
{
	GENERATED_BODY()

public:
	virtual UObject* CreateInstance(const UClass* ExpectedType, const UUserWidget* UserWidget, const UMVVMView* View) const override;

	/** Instances are owned by UPDUISubsystem and outlive individual widgets. */
	virtual void DestroyInstance(UObject* ViewModel, const UMVVMView* View) const override {}

#if WITH_EDITOR
	virtual bool DoesSupportViewModelClass(const UClass* Class) const override;
#endif
};
