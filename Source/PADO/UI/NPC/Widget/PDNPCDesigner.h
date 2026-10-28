#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"

class UVerticalBox;
class UCommonTextBlock;

/** Instantiates authored UMG templates; never creates visual controls or styles. */
namespace PDNPCDesigner
{
	PADO_API bool InstallLayout(UUserWidget* Owner, TSubclassOf<UUserWidget> LayoutClass);
	PADO_API UCommonTextBlock* AddText(UUserWidget* Owner, UVerticalBox* Parent, TSubclassOf<UUserWidget> RowClass,
		const FText& Text, bool bMuted = false, bool bTitle = false, FName Variant = NAME_None);
}
