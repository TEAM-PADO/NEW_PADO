// Copyright PADO. All Rights Reserved.
#include "UI/PDUIAuthoringLibrary.h"
#include "WidgetBlueprint.h"
#include "Animation/WidgetAnimation.h"
#include "Components/Widget.h"
#include "Blueprint/WidgetTree.h"

int32 UPDUIAuthoringLibrary::ValidateSourceGuids(UWidgetBlueprint* Blueprint, bool bRepair)
{
	if (!Blueprint) return INDEX_NONE;
	TSet<FName> Names;
	TSet<UWidget*> Reachable;
	if (Blueprint->WidgetTree) Blueprint->WidgetTree->ForEachWidget([&](UWidget* Widget)
	{
		if (Widget->GetOuter()==Blueprint->WidgetTree) {Reachable.Add(Widget);Names.Add(Widget->GetFName());}
	});
	TArray<UWidget*> Detached;
	Blueprint->ForEachSourceWidget([&](UWidget* Widget){ if (!Reachable.Contains(Widget)) Detached.Add(Widget); });
	for (const auto& Animation : Blueprint->Animations) if (Animation) Names.Add(Animation->GetFName());
	TMap<FName,FGuid> Updated=Blueprint->WidgetVariableNameToGuidMap;
	int32 Changes=Detached.Num();
	TSet<FGuid> Seen;
	for (auto It=Updated.CreateIterator();It;++It)
	{
		if (!Names.Contains(It.Key())) { It.RemoveCurrent();++Changes; }
		else if (!It.Value().IsValid() || Seen.Contains(It.Value())) { It.Value()=FGuid::NewGuid();Seen.Add(It.Value());++Changes; }
		else Seen.Add(It.Value());
	}
	for (FName Name:Names) if (!Updated.Contains(Name)) {Updated.Add(Name,FGuid::NewGuid());++Changes;}
	if (bRepair && Changes)
	{
		Blueprint->Modify();
		// Detached source objects are not serialized by WidgetTree::PreSave. Keeping
		// their GUIDs makes the NEXT load fail even if the current compile succeeds.
		// Named-slot content is reachable through ForEachWidget and is preserved.
		for (UWidget* Widget:Detached)
			Widget->Rename(*MakeUniqueObjectName(GetTransientPackage(),Widget->GetClass(),Widget->GetFName()).ToString(),GetTransientPackage(),REN_DontCreateRedirectors|REN_NonTransactional);
		Blueprint->WidgetVariableNameToGuidMap=MoveTemp(Updated);Blueprint->MarkPackageDirty();
	}
	return Changes;
}
