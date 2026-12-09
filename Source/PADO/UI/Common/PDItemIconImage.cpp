// Copyright PADO. All Rights Reserved.
#include "UI/Common/PDItemIconImage.h"
#include "UI/Common/PDUITheme.h"
#include "UI/Inventory/PDInventoryUISettings.h"
#include "Engine/Texture2D.h"
#include "Widgets/Images/SImage.h"
#include "UObject/ObjectKey.h"
#if WITH_EDITOR
#include "ImageCore.h"
#include "AssetRegistry/AssetRegistryModule.h"
#endif

namespace
{
	class SPDItemIconImage : public SImage
	{
		virtual int32 OnPaint(const FPaintArgs& Args,const FGeometry& Geometry,const FSlateRect& Culling,
			FSlateWindowElementList& Elements,int32 Layer,const FWidgetStyle& Style,bool bEnabled) const override
		{
			FWidgetStyle SharedStyle=Style;
			SharedStyle.BlendColorAndOpacityTint(UPDUITheme::Get()->ItemIconTint);
			return SImage::OnPaint(Args,Geometry,Culling,Elements,Layer,SharedStyle,bEnabled);
		}
	};

	const FBox2f FullRect(FVector2f::ZeroVector, FVector2f::UnitVector);
}

TSharedRef<SWidget> UPDItemIconImage::RebuildWidget()
{
	MyImage=SNew(SPDItemIconImage).FlipForRightToLeftFlowDirection(ShouldFlipForRightToLeftFlowDirection());
	return MyImage.ToSharedRef();
}

void UPDItemIconImage::SetIconTexture(UTexture2D* Texture)
{
	if (!bFrameToContent || !Texture)
	{
		SetBrushFromTexture(Texture, false);
		if (!bFrameToContent) return;
		FSlateBrush Reset = GetBrush();
		Reset.SetUVRegion(FullRect);
		SetBrush(Reset);
		return;
	}
	FBox2f Bounds = FindContentBounds(Texture);
	const FVector2f Pad = Bounds.GetSize() * ContentMargin;
	Bounds = FBox2f(Bounds.Min - Pad, Bounds.Max + Pad);
	// Clamp to the texture so the margin never samples outside it.
	Bounds = FBox2f(FVector2f::Max(Bounds.Min, FVector2f::ZeroVector), FVector2f::Min(Bounds.Max, FVector2f::UnitVector));
	FSlateBrush IconBrush = GetBrush();
	IconBrush.SetResourceObject(Texture);
	const FVector2f Size = Bounds.GetSize() * FVector2f(Texture->GetSizeX(), Texture->GetSizeY());
	IconBrush.ImageSize = FVector2D(FMath::Max(Size.X, 1.f), FMath::Max(Size.Y, 1.f));
	IconBrush.SetUVRegion(Bounds);
	SetBrush(IconBrush);
}

FBox2f UPDItemIconImage::FindContentBounds(UTexture2D* Texture)
{
	if (!Texture) return FullRect;
	static TMap<FObjectKey, FBox2f> Cache;
	if (const FBox2f* Found = Cache.Find(Texture)) return *Found;
	FBox2f Bounds = FullRect;
	bool bKnown = false;
#if WITH_EDITOR
	bKnown = ComputeContentBounds(Texture, Bounds);
#endif
	if (!bKnown)
	{
		if (const FPDIconContentBounds* Saved = GetDefault<UPDInventoryUISettings>()->IconContentBounds.Find(Texture))
			Bounds = FBox2f(FVector2f(Saved->Min), FVector2f(Saved->Max));
	}
	if (!Bounds.bIsValid || Bounds.GetArea() <= 0.f) Bounds = FullRect;
	Cache.Add(Texture, Bounds);
	return Bounds;
}

#if WITH_EDITOR
bool UPDItemIconImage::ComputeContentBounds(UTexture2D* Texture, FBox2f& OutBounds)
{
	if (!Texture || !Texture->Source.IsValid()) return false;
	FImage Source;
	if (!Texture->Source.GetMipImage(Source, 0)) return false;
	FImage Pixels;
	Source.CopyTo(Pixels, ERawImageFormat::BGRA8, EGammaSpace::sRGB);
	const TArrayView64<FColor> Colors = Pixels.AsBGRA8();
	const int32 Width = Pixels.SizeX, Height = Pixels.SizeY;
	int32 MinX = Width, MinY = Height, MaxX = -1, MaxY = -1;
	for (int32 Y = 0; Y < Height; ++Y)
		for (int32 X = 0; X < Width; ++X)
			if (Colors[int64(Y) * Width + X].A > 8)
			{
				MinX = FMath::Min(MinX, X); MaxX = FMath::Max(MaxX, X);
				MinY = FMath::Min(MinY, Y); MaxY = FMath::Max(MaxY, Y);
			}
	if (MaxX < MinX || MaxY < MinY) return false;
	OutBounds = FBox2f(FVector2f(float(MinX) / Width, float(MinY) / Height), FVector2f(float(MaxX + 1) / Width, float(MaxY + 1) / Height));
	return true;
}
#endif

void UPDInventoryUISettings::RefreshIconContentBounds()
{
#if WITH_EDITOR
	IAssetRegistry& Registry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
	FARFilter Filter;
	Filter.PackagePaths.Add(TEXT("/Game/PADO"));
	Filter.bRecursivePaths = true;
	Filter.ClassPaths.Add(UTexture2D::StaticClass()->GetClassPathName());
	TArray<FAssetData> Assets;
	Registry.GetAssets(Filter, Assets);
	IconContentBounds.Reset();
	for (const FAssetData& Asset : Assets)
	{
		const FString Name = Asset.AssetName.ToString();
		if (!Name.StartsWith(TEXT("T_Icon")) && !Name.EndsWith(TEXT("_Icon"))) continue;
		auto* Texture = Cast<UTexture2D>(Asset.GetAsset());
		FBox2f Bounds;
		if (!UPDItemIconImage::ComputeContentBounds(Texture, Bounds)) continue;
		FPDIconContentBounds& Entry = IconContentBounds.Add(Texture);
		Entry.Min = FVector2D(Bounds.Min);
		Entry.Max = FVector2D(Bounds.Max);
	}
	TryUpdateDefaultConfigFile();
#endif
}
