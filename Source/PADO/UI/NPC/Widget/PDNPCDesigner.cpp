#include "UI/NPC/Widget/PDNPCDesigner.h"
#include "Blueprint/WidgetTree.h"
#include "CommonTextBlock.h"
#include "Components/VerticalBox.h"
#include "UI/PDUILog.h"

bool PDNPCDesigner::InstallLayout(UUserWidget* Owner, TSubclassOf<UUserWidget> LayoutClass)
{
	if (Owner->WidgetTree && Owner->WidgetTree->RootWidget) return true;
	UUserWidget* Layout = LayoutClass ? CreateWidget<UUserWidget>(Owner, LayoutClass) : nullptr;
	if (!Layout || !Layout->WidgetTree || !Layout->WidgetTree->RootWidget)
	{
		UE_LOG(LogPDUI, Error, TEXT("%s: authored NPC layout is missing."), *Owner->GetName());
		return false;
	}
	Owner->WidgetTree = DuplicateObject<UWidgetTree>(Layout->WidgetTree, Owner, TEXT("NPCDesignerTree"));
	return true;
}

UCommonTextBlock* PDNPCDesigner::AddText(UUserWidget* Owner, UVerticalBox* Parent, TSubclassOf<UUserWidget> RowClass,
	const FText& Text, bool bMuted, bool bTitle, FName Variant)
{
	UUserWidget* Row = RowClass ? CreateWidget<UUserWidget>(Owner, RowClass) : nullptr;
	if (!Row || !Parent) return nullptr;
	UCommonTextBlock* Selected = nullptr;
	const FName SelectedName = !Variant.IsNone() ? Variant : bTitle ? TEXT("RowTitle") : bMuted ? TEXT("RowMuted") : TEXT("RowText");
	for (FName Name : { FName(TEXT("RowText")), FName(TEXT("RowTitle")), FName(TEXT("RowMuted")), FName(TEXT("RowNegative")), FName(TEXT("RowPositive")) })
	{
		if (auto* Block = Cast<UCommonTextBlock>(Row->GetWidgetFromName(Name)))
		{
			Block->SetVisibility(Name == SelectedName ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
			if (Name == SelectedName) { Block->SetText(Text); Selected = Block; }
		}
	}
	Parent->AddChildToVerticalBox(Row);
	return Selected;
}
