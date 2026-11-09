#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"

class UVerticalBox;
class UCommonTextBlock;

/** Instantiates authored UMG templates; never creates visual controls or styles. */
namespace PDNPCDesigner
{
	/** The actual authored instance, or Owner when its own WBP already contains the layout. */
	PADO_API UUserWidget* GetLayout(const UUserWidget* Owner);
	/** Resolve within the authored instance; do not search unrelated nested components by name. */
	PADO_API UWidget* FindWidget(const UUserWidget* Owner, FName Name);
	PADO_API bool InstallLayout(UUserWidget* Owner, TSubclassOf<UUserWidget> LayoutClass);
	PADO_API UCommonTextBlock* ConfigureTextRow(UUserWidget& Row, const FText& Text,
		bool bMuted = false, bool bTitle = false, FName Variant = NAME_None);
	PADO_API UCommonTextBlock* AddText(UUserWidget* Owner, UVerticalBox* Parent, TSubclassOf<UUserWidget> RowClass,
		const FText& Text, bool bMuted = false, bool bTitle = false, FName Variant = NAME_None);
}
