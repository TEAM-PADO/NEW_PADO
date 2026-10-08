#pragma once
#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "PDFrontEndGameMode.generated.h"

/** Menu-map-only mode. No gameplay pawn or gameplay state is created here. */
UCLASS()
class PADO_API APDFrontEndGameMode : public AGameModeBase
{
	GENERATED_BODY()
public:
	APDFrontEndGameMode() { DefaultPawnClass = nullptr; }
};
