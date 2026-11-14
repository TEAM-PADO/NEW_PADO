// Copyright PADO. All Rights Reserved.
#pragma once
#include "CoreMinimal.h"
#include "UI/Common/PDUIAccentMotion.h"
#include "PDAuthoredButtonAccent.generated.h"

class UButton;
class UUserWidget;

/** Binds an authored FX_<ButtonName> overlay to an existing UMG button without replacing its actions. */
UCLASS()
class UPDAuthoredButtonAccent : public UObject
{
	GENERATED_BODY()
public:
	static void BindAll(UUserWidget& Owner,TArray<TObjectPtr<UPDAuthoredButtonAccent>>& Bindings);
	void Shutdown();
private:
	UFUNCTION() void Hovered();
	UFUNCTION() void Unhovered();
	TWeakObjectPtr<UUserWidget> Owner;
	TWeakObjectPtr<UButton> Button;
	FPDUIAccentMotion Motion;
};
