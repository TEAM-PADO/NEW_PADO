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
	/** 탄창 특성의 재장전 몽타주에서 충전이 일어나는 시각(재생 속도 1 기준)이다. 탄창이나 몽타주가 없으면 0이다. */
	UFUNCTION(BlueprintPure, Category = "PD|Item|Authoring")
	static float GetReloadCompleteTime(const UPDItemDefinition* Definition);
};
