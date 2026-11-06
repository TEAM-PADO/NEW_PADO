// Copyright PADO. All Rights Reserved.
#pragma once
#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Blueprint/WidgetTree.h"

/** Small helpers for native compatibility hosts and repeated authored prototypes. No layout/style defaults. */
namespace PDUIAuthored
{
	PADO_API bool Install(UUserWidget& Owner, const TCHAR* AssetClassPath);
	/** Plays an optional UMG animation authored in this WBP; no native timing or visual defaults. */
	PADO_API void PlayMotion(UUserWidget& Owner, FName AnimationName);
	PADO_API void InitializeClone(UUserWidget& Owner,UWidget& Widget);
	PADO_API UWidget* CloneBranch(UUserWidget& Owner,UWidget& Prototype);
	template<typename T> T* Find(UUserWidget& Owner, const TCHAR* Name)
	{
		return Cast<T>(Owner.GetWidgetFromName(FName(Name)));
	}
	template<typename T> T* Clone(UUserWidget& Owner, T* Prototype)
	{
		if (!Prototype) return nullptr;
		return Cast<T>(CloneBranch(Owner,*Prototype));
	}
	PADO_API void CopyVerticalSlot(const UWidget& Prototype, UWidget& Target);
	PADO_API UWidget* FindDescendant(UWidget& Root,FName Name);
}
