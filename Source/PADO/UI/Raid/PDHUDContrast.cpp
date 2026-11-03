#include "UI/Raid/PDHUDContrast.h"

#include "Blueprint/SlateBlueprintLibrary.h"
#include "Blueprint/UserWidget.h"
#include "Blueprint/WidgetLayoutLibrary.h"
#include "Components/Image.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Engine/TextureRenderTarget2D.h"
#include "HAL/IConsoleManager.h"
#include "Misc/App.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "RenderGraphBuilder.h"
#include "RenderGraphUtils.h"
#include "SceneViewExtension.h"
#include "ScreenPass.h"
#include "TextureResource.h"

namespace
{
	constexpr float SampleInterval = .2f;
	const FName ImageNames[] = { TEXT("Adaptive_Compass"), TEXT("Adaptive_Health"), TEXT("Adaptive_Items") };
	TAutoConsoleVariable<int32> CVarHUDContrast(TEXT("pd.UI.AdaptiveHUDContrast"), 1,
		TEXT("Adaptive HUD backdrops. 0: off, 1: three GPU-only regions at 5 Hz."));
}

/** All mutable members below are render-thread owned; requests are ordered render commands. */
class FPDHUDContrastView final : public FWorldSceneViewExtension
{
public:
	FPDHUDContrastView(const FAutoRegister& AutoRegister, UWorld* World, FViewport* InViewport, int32 InController)
		: FWorldSceneViewExtension(AutoRegister, World), Viewport(InViewport), Controller(InController) {}

	void Request(const TArray<FVector4f>& InRegions, const FTextureRHIRef& InTarget)
	{
		check(IsInRenderingThread());
		Regions = InRegions;
		Target = InTarget;
	}

	virtual void SetupViewFamily(FSceneViewFamily&) override {}
	virtual void SetupView(FSceneViewFamily&, FSceneView&) override {}
	virtual void BeginRenderViewFamily(FSceneViewFamily&) override {}

	virtual bool IsActiveThisFrame_Internal(const FSceneViewExtensionContext& Context) const override
	{
		return Context.Viewport == Viewport && !Context.IsStereoSupported()
			&& FWorldSceneViewExtension::IsActiveThisFrame_Internal(Context);
	}

	virtual void PostRenderViewFamily_RenderThread(FRDGBuilder& GraphBuilder, FSceneViewFamily& Family) override
	{
		if (!Target.IsValid() || Regions.Num() != 3) return;
		// The finished viewport texture is available here, before Slate paints the HUD.
		// This avoids a second camera, full-screen copies and post-process output overrides.
		const FSceneView* LocalView = nullptr;
		for (const FSceneView* Candidate : Family.Views)
			if (Candidate->PlayerIndex == Controller && !Candidate->bIsSceneCapture) LocalView = Candidate;
		if (!LocalView) return;
		FRDGTextureRef Input = TryCreateViewFamilyTexture(GraphBuilder, Family);
		if (Input && !Input->Desc.IsTextureArray())
		{
			RDG_EVENT_SCOPE(GraphBuilder, "PD.HUDContrast.5Hz");
			const auto Desc = [](FIntPoint Size)
			{
				return FRDGTextureDesc::Create2D(Size, PF_FloatRGBA, FClearValueBinding::Black,
					ETextureCreateFlags::RenderTargetable | ETextureCreateFlags::ShaderResource);
			};
			FRDGTextureRef Tiles = GraphBuilder.CreateTexture(Desc(FIntPoint(12, 4)), TEXT("PD.HUDContrast.Tiles"));
			FRDGTextureRef Half = GraphBuilder.CreateTexture(Desc(FIntPoint(6, 2)), TEXT("PD.HUDContrast.Half"));
			FRDGTextureRef Output = RegisterExternalTexture(GraphBuilder, Target, TEXT("PD.HUDContrast.Sample"));
			AddClearRenderTargetPass(GraphBuilder, Tiles, FLinearColor::Black);
			AddClearRenderTargetPass(GraphBuilder, Half, FLinearColor::Black);
			for (int32 I = 0; I < 3; ++I)
			{
				const FVector4f& UV = Regions[I];
				const FIntRect Bounds = LocalView->UnscaledViewRect;
				const FIntPoint Min = Bounds.Min + FIntPoint(FMath::FloorToInt(UV.X * Bounds.Width()), FMath::FloorToInt(UV.Y * Bounds.Height()));
				const FIntPoint Max = Bounds.Min + FIntPoint(FMath::CeilToInt(UV.Z * Bounds.Width()), FMath::CeilToInt(UV.W * Bounds.Height()));
				AddDrawTexturePass(GraphBuilder, *LocalView, Input, Tiles,
					Min, FIntPoint(FMath::Max(1, Max.X - Min.X), FMath::Max(1, Max.Y - Min.Y)),
					FIntPoint(I * 4, 0), FIntPoint(4, 4), TStaticSamplerState<SF_Bilinear, AM_Clamp, AM_Clamp, AM_Clamp>::GetRHI());
			}
			// Two bilinear reductions average each 4x4 tile without a custom shader or CPU readback.
			AddDrawTexturePass(GraphBuilder, *LocalView, Tiles, Half, FIntPoint::ZeroValue, FIntPoint(12, 4),
				FIntPoint::ZeroValue, FIntPoint(6, 2), TStaticSamplerState<SF_Bilinear, AM_Clamp, AM_Clamp, AM_Clamp>::GetRHI());
			AddDrawTexturePass(GraphBuilder, *LocalView, Half, Output, FIntPoint::ZeroValue, FIntPoint(6, 2),
				FIntPoint::ZeroValue, FIntPoint(3, 1), TStaticSamplerState<SF_Bilinear, AM_Clamp, AM_Clamp, AM_Clamp>::GetRHI());
			GraphBuilder.SetTextureAccessFinal(Output, ERHIAccess::SRVMask);
			Target.SafeRelease();
		}
	}

private:
	FViewport* const Viewport;
	const int32 Controller;
	TArray<FVector4f> Regions;
	FTextureRHIRef Target;
};

TSharedPtr<FPDHUDContrast> FPDHUDContrast::Create(UUserWidget& HUD)
{
	ULocalPlayer* Local = HUD.GetOwningLocalPlayer();
	if (!FApp::CanEverRender() || !HUD.GetWorld() || !HUD.GetWorld()->IsGameWorld()
		|| !Local || !Local->ViewportClient || !Local->ViewportClient->Viewport) return nullptr;
	TSharedPtr<FPDHUDContrast> Result(new FPDHUDContrast);
	Result->Owner = &HUD;
	Result->Player = Local;
	for (int32 I = 0; I < 3; ++I)
	{
		auto* Image = Cast<UImage>(HUD.GetWidgetFromName(ImageNames[I]));
		if (!Image || !Image->GetDynamicMaterial()) return nullptr;
		Result->Images[I] = Image;
		Result->Materials[I] = Image->GetDynamicMaterial();
	}
	for (int32 I = 0; I < 2; ++I)
	{
		const FName Name = MakeUniqueObjectName(GetTransientPackage(), UTextureRenderTarget2D::StaticClass(), TEXT("HUDContrastSample"));
		auto* Texture = NewObject<UTextureRenderTarget2D>(GetTransientPackage(), Name);
		Texture->ClearColor = FLinearColor::Black;
		Texture->Filter = TF_Nearest;
		Texture->InitCustomFormat(3, 1, PF_FloatRGBA, true);
		Texture->UpdateResourceImmediate(true);
		Result->Samples[I].Reset(Texture);
	}
	for (int32 I = 0; I < 3; ++I)
	{
		auto* Material = Result->Materials[I].Get();
		Material->SetTextureParameterValue(TEXT("SampleA"), Result->Samples[0].Get());
		Material->SetTextureParameterValue(TEXT("SampleB"), Result->Samples[1].Get());
		Material->SetScalarParameterValue(TEXT("Region"), (I + .5f) / 3.f);
	}
	Result->View = FSceneViewExtensions::NewExtension<FPDHUDContrastView>(HUD.GetWorld(), Local->ViewportClient->Viewport, Local->GetControllerId());
	return Result;
}

FPDHUDContrast::~FPDHUDContrast()
{
	if (View)
	{
		ENQUEUE_RENDER_COMMAND(PDStopHUDContrast)([Extension = View](FRHICommandListImmediate&)
		{
			Extension->Request({}, nullptr);
		});
	}
}

void FPDHUDContrast::Update(float DeltaSeconds)
{
	UUserWidget* HUD = Owner.Get();
	ULocalPlayer* Local = Player.Get();
	if (!HUD || !Local) return;
	const bool bWanted = CVarHUDContrast.GetValueOnGameThread() != 0;
	if (bWanted != bEnabled)
	{
		bEnabled = bWanted;
		for (const auto& Image : Images)
			if (Image.IsValid()) Image->SetVisibility(bEnabled ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
		if (!bEnabled)
		{
			ENQUEUE_RENDER_COMMAND(PDDisableHUDContrast)([Extension = View](FRHICommandListImmediate&) { Extension->Request({}, nullptr); });
		}
	}
	if (!bEnabled) return;
	UWidget* Canvas = HUD->GetWidgetFromName(TEXT("Canvas_HUD"));
	if (!Canvas || Canvas->GetVisibility() == ESlateVisibility::Collapsed) return;
	Elapsed += FMath::Max(0.f, DeltaSeconds);
	if (Elapsed >= SampleInterval)
	{
		const FVector2D ViewportSize = UWidgetLayoutLibrary::GetViewportSize(HUD);
		if (ViewportSize.X <= 0 || ViewportSize.Y <= 0 || Local->Size.X <= 0 || Local->Size.Y <= 0) return;
		TArray<FVector4f> Rects;
		for (int32 I = 0; I < 3; ++I)
		{
			UImage* Image = Images[I].Get();
			if (!Image || Image->GetCachedGeometry().GetLocalSize().IsNearlyZero()) return;
			FVector2D Min, Max, Unused;
			USlateBlueprintLibrary::LocalToViewport(HUD, Image->GetCachedGeometry(), FVector2D::ZeroVector, Min, Unused);
			USlateBlueprintLibrary::LocalToViewport(HUD, Image->GetCachedGeometry(), Image->GetCachedGeometry().GetLocalSize(), Max, Unused);
			Min = (Min / ViewportSize - Local->Origin) / Local->Size;
			Max = (Max / ViewportSize - Local->Origin) / Local->Size;
			Rects.Add(FVector4f(FMath::Clamp(Min.X, 0., 1.), FMath::Clamp(Min.Y, 0., 1.), FMath::Clamp(Max.X, 0., 1.), FMath::Clamp(Max.Y, 0., 1.)));
		}
		Current ^= 1;
		Elapsed = 0.f;
		FTextureRenderTargetResource* Resource = Samples[Current]->GameThread_GetRenderTargetResource();
		ENQUEUE_RENDER_COMMAND(PDRequestHUDContrast)([Extension = View, Rects = MoveTemp(Rects), Resource](FRHICommandListImmediate&)
		{
			Extension->Request(Rects, Resource->GetRenderTargetTexture());
		});
	}
	const float Blend = FMath::SmoothStep(0.f, .16f, Elapsed);
	for (const auto& WeakMaterial : Materials)
	{
		if (auto* Material = WeakMaterial.Get())
		{
			Material->SetScalarParameterValue(TEXT("Current"), Current);
			Material->SetScalarParameterValue(TEXT("Blend"), Blend);
		}
	}
}
