#include "UI/Journal/PDQuestPresentation.h"
#include "UI/NPC/Service/PDServiceViewModel.h"
#include "NPC/Service/Struct/PDServiceQuestData.h"
#include "Components/Image.h"
#include "Engine/Texture2D.h"

FText PDQuestPresentation::Story(const FPDServiceQuestData& Quest,bool bCompleted)
{
	const FName Key=bCompleted && !Quest.RecordTextKey.IsNone() ? Quest.RecordTextKey
		: !Quest.BriefingKey.IsNone() ? Quest.BriefingKey : Quest.AcceptLineKey;
	return UPDServiceViewModel::Text(*Key.ToString());
}
FText PDQuestPresentation::Objective(const FPDQuestObjective& Goal,const UDataTable* Targets)
{
	if(!Goal.Description.IsEmpty()) return Goal.Description;
	TArray<FText> Names;
	for(FName Id:Goal.Targets)
	{
		const auto* Target=Targets ? Targets->FindRow<FPDQuestTargetData>(Id,TEXT("Objective display"),false) : nullptr;
		Names.Add(Target && !Target->DisplayName.IsEmpty() ? Target->DisplayName : FText::FromName(Id));
	}
	const FText Name=FText::Join(NSLOCTEXT("PADO.Quest","TargetOr"," 또는 "),Names);
	switch(Goal.Type)
	{
	case EPDQuestObjectiveType::Visit:return FText::Format(NSLOCTEXT("PADO.Quest","VisitGoal","방문 · {0}"),Name);
	case EPDQuestObjectiveType::Kill:return FText::Format(NSLOCTEXT("PADO.Quest","KillGoal","처치 · {0}"),Name);
	default:return FText::Format(NSLOCTEXT("PADO.Quest","ExtractGoal","개인 탈출 성공 · {0}"),Name);
	}
}
void PDQuestPresentation::SetArtwork(UImage& Image,UTexture2D* Texture,const FSlateBrush& Fallback)
{
	FSlateBrush Brush=Image.GetBrush();
	Brush.SetResourceObject(Texture ? Texture : Fallback.GetResourceObject());
	Brush.SetUVRegion(Texture ? FBox2f(FVector2f(0,0),FVector2f(1,1)) : FBox2f(Fallback.GetUVRegion()));
	Image.SetBrush(Brush);
}
