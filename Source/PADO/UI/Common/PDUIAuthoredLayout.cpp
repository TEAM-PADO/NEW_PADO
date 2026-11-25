// Copyright PADO. All Rights Reserved.
#include "UI/Common/PDUIAuthoredLayout.h"
#include "UI/PDActivatableWidget.h"
#include "UI/Common/PDUserWidget.h"
#include "Blueprint/WidgetBlueprintGeneratedClass.h"
#include "Components/VerticalBoxSlot.h"
#include "Components/PanelWidget.h"
#include "UI/PDUILog.h"
#include "Animation/WidgetAnimation.h"
#include "UObject/UnrealType.h"

void PDUIAuthored::PlayMotion(UUserWidget& Owner, const FName AnimationName)
{
	const auto* Property = FindFProperty<FObjectPropertyBase>(Owner.GetClass(), AnimationName);
	auto* Animation = Property ? Cast<UWidgetAnimation>(Property->GetObjectPropertyValue_InContainer(&Owner)) : nullptr;
	if (!Animation) return;
	Owner.StopAnimation(Animation);
	Owner.PlayAnimation(Animation, 0.f, 1, EUMGSequencePlayMode::Forward, 1.f, true);
}

UWidget* PDUIAuthored::CloneBranch(UUserWidget& Owner,UWidget& Prototype)
{
	auto* Source=Prototype.GetTypedOuter<UWidgetTree>();
	if (!Source) return nullptr;
	UWidgetTree* Copy=nullptr;
	{
		// UMG children are siblings owned by WidgetTree, not by their visual parent.
		// Duplicating just a SizeBox would retain its original child references.
		TGuardValue<TObjectPtr<UPanelSlot>> Detach(Prototype.Slot,nullptr);
		TGuardValue<TObjectPtr<UWidget>> Root(Source->RootWidget,&Prototype);
		TGuardValue<TMap<FName,TObjectPtr<UWidget>>> NamedSlots(Source->NamedSlotBindings,{});
		Copy=DuplicateObject<UWidgetTree>(Source,&Owner,MakeUniqueObjectName(&Owner,UWidgetTree::StaticClass(),TEXT("AuthoredRow")));
	}
	UWidget* Widget=Copy->RootWidget;
	Widget->Slot=nullptr;
	const FName Name=MakeUniqueObjectName(Owner.WidgetTree,Prototype.GetClass(),Prototype.GetFName());
	Widget->Rename(*Name.ToString(),Copy,REN_DontCreateRedirectors|REN_NonTransactional);
	// The copied tree stays alive through the row's Outer while the row is attached to its list.
	InitializeClone(Owner,*Widget);
	return Widget;
}

void PDUIAuthored::InitializeClone(UUserWidget& Owner,UWidget& Widget)
{
	if (auto* User=Cast<UUserWidget>(&Widget))
	{
		User->SetPlayerContext(Owner.GetPlayerContext());
		User->Initialize();
	}
	else if (auto* Panel=Cast<UPanelWidget>(&Widget))
		for (auto* Child : Panel->GetAllChildren()) InitializeClone(Owner,*Child);
}

bool PDUIAuthored::Install(UUserWidget& Owner, const TCHAR* AssetClassPath)
{
	if (Owner.WidgetTree && Owner.WidgetTree->RootWidget) return true;
	auto* Class=LoadClass<UUserWidget>(nullptr,AssetClassPath);
	auto* Generated=Cast<UWidgetBlueprintGeneratedClass>(Class);
	if (!Generated || !Generated->GetWidgetTreeArchetype() || !Generated->GetWidgetTreeArchetype()->RootWidget)
	{
		UE_LOG(LogPDUI,Error,TEXT("%s: missing authored UI layout %s"),*Owner.GetName(),AssetClassPath);
		return false;
	}
	Owner.DuplicateAndInitializeFromWidgetTree(Generated->GetWidgetTreeArchetype(),{});
	if (const auto* Authored = Cast<UPDActivatableWidget>(Generated->GetDefaultObject()))
		Authored->GetChromeAppearance().Apply(Owner);
	else if (const auto* AuthoredPart = Cast<UPDUserWidget>(Generated->GetDefaultObject()))
		AuthoredPart->GetChromeAppearance().Apply(Owner);
	return true;
}

UWidget* PDUIAuthored::FindDescendant(UWidget& Root,FName Name)
{
	if (Root.GetFName()==Name) return &Root;
	if (auto* Panel=Cast<UPanelWidget>(&Root))
		for (auto* Child : Panel->GetAllChildren())
			if (auto* Found=FindDescendant(*Child,Name)) return Found;
	return nullptr;
}

void PDUIAuthored::CopyVerticalSlot(const UWidget& Prototype,UWidget& Target)
{
	const auto* Source=Cast<UVerticalBoxSlot>(Prototype.Slot);
	auto* Destination=Cast<UVerticalBoxSlot>(Target.Slot);
	if (!Source || !Destination) return;
	Destination->SetPadding(Source->GetPadding());
	Destination->SetSize(Source->GetSize());
	Destination->SetHorizontalAlignment(Source->GetHorizontalAlignment());
	Destination->SetVerticalAlignment(Source->GetVerticalAlignment());
}
