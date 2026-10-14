#pragma once
#include "CoreMinimal.h"
#include "AttributeSet.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "PDItemAuthoringLibrary.generated.h"

class UPDItemDefinition;

/** Editor scripting bridge for FProperty-backed GameplayAttributes, which Python cannot construct by name. */
UCLASS()
class TPSPORTEDITOR_API UPDItemAuthoringLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()
public:
	UFUNCTION(BlueprintPure, Category = "PD|Item|Authoring")
	static FGameplayAttribute MakeGameplayAttribute(TSubclassOf<UAttributeSet> AttributeSetClass, FName AttributeName);
	UFUNCTION(BlueprintCallable, Category = "PD|Item|Authoring")
	static bool ValidateItemDefinition(UPDItemDefinition* Definition, FString& OutError);
};
