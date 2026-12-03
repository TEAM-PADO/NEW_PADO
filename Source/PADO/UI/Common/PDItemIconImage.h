// Copyright PADO. All Rights Reserved.
#pragma once
#include "CoreMinimal.h"
#include "Components/Image.h"
#include "PDItemIconImage.generated.h"

class UTexture2D;

/** Shared item artwork primitive. Containers retain their own layout, frame and count labels. */
UCLASS(meta=(DisplayName="PADO Item Icon"))
class PADO_API UPDItemIconImage : public UImage
{
	GENERATED_BODY()
public:
	/**
	 * Show only the painted part of the icon: transparent borders are cropped through the brush UV region
	 * and the desired size follows the cropped aspect, so a parent ScaleBox fills the authored frame.
	 * Use for large detail artwork; inventory cells keep the full square so grid items stay comparable.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="PADO|Icon")
	bool bFrameToContent = false;

	/** Space kept around the cropped artwork, as a fraction of the cropped size. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="PADO|Icon", meta=(ClampMin="0", ClampMax="0.5", EditCondition="bFrameToContent"))
	float ContentMargin = 0.04f;

	/** Binds a texture, honoring bFrameToContent. Authored ImageSize is kept when framing is off. */
	void SetIconTexture(UTexture2D* Texture);

	/** Painted area of an icon texture in UV space (full rect when unknown). */
	static FBox2f FindContentBounds(UTexture2D* Texture);
#if WITH_EDITOR
	/** Scans the source pixels; editor only because cooked textures carry no CPU copy. */
	static bool ComputeContentBounds(UTexture2D* Texture, FBox2f& OutBounds);
#endif
protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
};
