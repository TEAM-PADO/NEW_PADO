#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "PDUITheme.generated.h"

class UUserWidget;
class UTexture2D;
class UCommonButtonStyle;
class UStringTable;

/** Presentation tokens, deliberately replaceable. Widget layout remains editable in WBP. */
UCLASS(BlueprintType)
class PADO_API UPDUITheme : public UDataAsset
{
	GENERATED_BODY()
public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FLinearColor Panel = FLinearColor(.025f,.045f,.055f,1);
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FLinearColor Surface = FLinearColor(.045f,.075f,.085f,1);
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FLinearColor Accent = FLinearColor(0,.43f,.45f,1);
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FLinearColor Foreground = FLinearColor(.9f,.95f,.95f,1);
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FLinearColor Muted = FLinearColor(.48f,.6f,.62f,1);
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FLinearColor Line = FLinearColor(.15f,.22f,.24f,1);
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FLinearColor Dim = FLinearColor(0,0,0,.7f);
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FVector2D MenuSize = FVector2D(1080,720);
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FVector2D MainMenuSize = FVector2D(1600,900);
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FVector2D MainMenuOffset = FVector2D(64,160);
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float MainMenuButtonWidth = 340;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FVector2D SettingsSize = FVector2D(1160,800);
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FMargin PanelPadding = FMargin(32,24);
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 BodyFontSize = 18;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 TitleFontSize = 32;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float RowHeight = 56;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TSoftObjectPtr<UTexture2D> MenuBackground;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TSubclassOf<UCommonButtonStyle> ButtonStyle;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TSubclassOf<UCommonButtonStyle> AccentButtonStyle;
	/** Hard reference also makes the menu's String Table discoverable during cooking. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TObjectPtr<UStringTable> FrontEndTextTable;
	static const UPDUITheme* Get();
	static void Apply(UUserWidget* Widget);
};
