// Copyright PADO. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "CommonUserWidget.h"
#include "UI/PDActivatableWidget.h"
#include "UI/Station/ViewModel/PDStationViewModel.h"
#include "PDStationPartyWidget.generated.h"

class UImage;
class UCommonTextBlock;
class UVerticalBox;
class UPDButtonBase;
class UTexture2D;

/** Client-local display cache. Uses the existing Steam SDK lifetime; never starts a session. */
UCLASS()
class PADO_API UPDPartyPortraitCache : public UGameInstanceSubsystem
{
	GENERATED_BODY()
public:
	UTexture2D* FindPortrait(const APlayerState* Player);
private:
	UPROPERTY(Transient) TMap<FString,TObjectPtr<UTexture2D>> Portraits;
	TMap<FString,double> NextAttempt;
};

UCLASS(Abstract, Blueprintable)
class PADO_API UPDStationMemberWidget : public UCommonUserWidget
{
	GENERATED_BODY()
public:
	void SetMember(const FPDStationMemberView& Member);
protected:
	virtual void NativeTick(const FGeometry& Geometry, float Delta) override;
private:
	void RefreshPortrait();
	UPROPERTY(Transient) TObjectPtr<APlayerState> MemberPlayer;
	UPROPERTY(meta=(BindWidget)) TObjectPtr<UImage> Image_Avatar;
	UPROPERTY(meta=(BindWidget)) TObjectPtr<UCommonTextBlock> Text_MemberName;
	UPROPERTY(meta=(BindWidget)) TObjectPtr<UCommonTextBlock> Text_MemberReady;
	float PortraitRetry=0.f;
};

/** A small read-only roster, available over the home and NPC screens. */
UCLASS(Abstract, Blueprintable)
class PADO_API UPDStationPartyWidget : public UPDActivatableWidget
{
	GENERATED_BODY()
public:
	UPDStationPartyWidget(const FObjectInitializer& Initializer);
	void SetMembers(const TArray<FPDStationMemberView>& Members);
protected:
	virtual void NativeOnInitialized() override;
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual bool NativeOnHandleBackAction() override;
	virtual UWidget* NativeGetDesiredFocusTarget() const override;
	UPROPERTY(EditDefaultsOnly) TSubclassOf<UPDStationMemberWidget> MemberRowClass;
private:
	void Refresh();
	UPROPERTY(meta=(BindWidget)) TObjectPtr<UVerticalBox> Panel_Members;
	UPROPERTY(meta=(BindWidget)) TObjectPtr<UPDButtonBase> Button_Close;
	UPROPERTY(meta=(BindWidget)) TObjectPtr<UCommonTextBlock> Text_Count;
	UPROPERTY(Transient) TObjectPtr<UPDStationViewModel> Model;
	FDelegateHandle Changed;
};
