#pragma once
#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "PDOTYQuestTestGameMode.generated.h"
UCLASS()
class PADO_API APDOTYQuestTestGameMode : public AGameModeBase
{
 GENERATED_BODY()
public:
 APDOTYQuestTestGameMode();
 virtual void InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage) override;
};
