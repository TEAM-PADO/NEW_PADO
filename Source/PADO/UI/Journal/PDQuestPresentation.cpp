#include "UI/Journal/PDQuestPresentation.h"
#include "NPC/Service/PDQuestEvaluation.h"
#include "Item/Catalog/PDItemCatalog.h"
#include "Item/Definition/PDItemDefinition.h"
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

FText PDQuestPresentation::GoalLabel(const FPDQuestGoalProgress& Goal, const FPDServiceQuestData& Quest,
	const UPDItemCatalog* Catalog, const UDataTable* Targets)
{
	if (!Goal.bMaterial)
		return Quest.Objectives.IsValidIndex(Goal.DefinitionIndex) ? Objective(Quest.Objectives[Goal.DefinitionIndex], Targets) : FText::GetEmpty();
	const auto Tag = FGameplayTag::RequestGameplayTag(Goal.Id, false);
	const auto* Definition = Catalog && Tag.IsValid() ? Catalog->FindDefinition(Tag) : nullptr;
	return Definition && !Definition->DisplayName.IsEmpty() ? Definition->DisplayName : UPDServiceViewModel::Text(*(TEXT("Item.") + Goal.Id.ToString()));
}

FText PDQuestPresentation::SubmissionReason(const FPDQuestEvaluation& Evaluation)
{
	switch (Evaluation.Reason)
	{
	case EPDQuestBlockReason::None: return FText::GetEmpty();
	case EPDQuestBlockReason::UnknownQuest: return NSLOCTEXT("PADO.Quest", "UnknownDefinition", "의뢰 정보를 불러올 수 없습니다.");
	case EPDQuestBlockReason::AlreadyCompleted: return NSLOCTEXT("PADO.Quest", "AlreadyCompleted", "이미 완료한 의뢰입니다.");
	case EPDQuestBlockReason::AutomaticQuest: return NSLOCTEXT("PADO.Quest", "Automatic", "자동으로 진행되는 의뢰입니다.");
	case EPDQuestBlockReason::NotAccepted: return NSLOCTEXT("PADO.Quest", "NotAccepted", "먼저 의뢰를 수락하세요.");
	case EPDQuestBlockReason::InventoryLoading: return NSLOCTEXT("PADO.Quest", "InventoryLoading", "물품 정보를 불러오는 중입니다.");
	case EPDQuestBlockReason::InvalidDefinition: return NSLOCTEXT("PADO.Quest", "InvalidDefinition", "의뢰 물품·보상 정보를 확인할 수 없습니다.");
	case EPDQuestBlockReason::MissingMaterials: return NSLOCTEXT("PADO.Quest", "MissingMaterials", "제출할 물품이 부족합니다.");
	case EPDQuestBlockReason::ObjectivesIncomplete: return NSLOCTEXT("PADO.Quest", "ObjectivesIncomplete", "아직 달성하지 못한 목표가 있습니다.");
	case EPDQuestBlockReason::RewardSpace: return NSLOCTEXT("PADO.Quest", "RewardSpace", "보상을 받을 가방·창고 공간이 부족합니다.");
	case EPDQuestBlockReason::NotInStation: return NSLOCTEXT("PADO.Quest", "NotInStation", "정거장에서 의뢰를 제출할 수 있습니다.");
	case EPDQuestBlockReason::ReadyLocked: return NSLOCTEXT("PADO.Quest", "ReadyLocked", "출격 준비를 취소한 뒤 제출할 수 있습니다.");
	case EPDQuestBlockReason::ProfileLoading: return NSLOCTEXT("PADO.Quest", "ProfileLoading", "개인 물품 정보를 불러오는 중입니다.");
	case EPDQuestBlockReason::ProgressLoading: return NSLOCTEXT("PADO.Quest", "ProgressLoading", "의뢰 기록을 불러오는 중입니다.");
	case EPDQuestBlockReason::VendorUnavailable: return NSLOCTEXT("PADO.Quest", "VendorUnavailable", "의뢰를 맡긴 상인과 대화해야 합니다.");
	}
	return FText::GetEmpty();
}
