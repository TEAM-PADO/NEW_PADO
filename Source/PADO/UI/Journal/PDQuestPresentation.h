#pragma once
#include "CoreMinimal.h"
#include "Styling/SlateBrush.h"

class UImage;
class UTexture2D;
class UDataTable;
struct FPDQuestObjective;
struct FPDServiceQuestData;
struct FPDQuestEvaluation;
struct FPDQuestGoalProgress;
class UPDItemCatalog;
namespace PDQuestPresentation
{
	PADO_API FText Story(const FPDServiceQuestData& Quest,bool bCompleted);
	PADO_API FText Objective(const FPDQuestObjective& Goal,const UDataTable* Targets);
	PADO_API FText GoalLabel(const FPDQuestGoalProgress& Goal, const FPDServiceQuestData& Quest, const UPDItemCatalog* Catalog, const UDataTable* Targets);
	PADO_API FText SubmissionReason(const FPDQuestEvaluation& Evaluation);
	/** Changes content resource/UV only. The image's layout, tint, size and rounded drawing remain authored. */
	PADO_API void SetArtwork(UImage& Image,UTexture2D* Texture,const FSlateBrush& Fallback);
}
