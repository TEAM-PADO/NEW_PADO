#pragma once
#include "CoreMinimal.h"
#include "Character/PDPlayerController.h"
#include "PDOTYQuestTestPlayerController.generated.h"
class APDOTYQuestTestActor;
UCLASS()
class PADO_API APDOTYQuestTestPlayerController : public APDPlayerController
{
 GENERATED_BODY()
public:
 UFUNCTION(BlueprintCallable) bool TryTestInteract();
 APDOTYQuestTestActor* FindNearestTestActor() const;
 bool IsInteractionPromptVisible() const;
protected:
 virtual void SetupInputComponent() override;
 virtual void PlayerTick(float DeltaTime) override;
private:
 void HandleTestInteract();
};
