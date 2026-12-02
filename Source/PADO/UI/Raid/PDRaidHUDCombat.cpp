#include "UI/Raid/PDRaidHUDWidget.h"
#include "Character/PDCharacterBase.h"
#include "Core/Raid/PDRaidGameState.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "Rendering/DrawElements.h"
#include "SceneView.h"
#include "UI/Raid/PDAllyMarkerDrawing.h"
#include "UI/Raid/PDRaidHUDUMG.h"

#include "Blueprint/WidgetLayoutLibrary.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "UI/Raid/ViewModel/PDRaidHUDViewModel.h"

const APDCharacterBase* UPDRaidHUDWidget::GetDamageDirectionPawn() const
{
	const auto* Raid = GetWorld() ? GetWorld()->GetGameState<APDRaidGameState>() : nullptr;
	const auto* Player = GetOwningPlayer();
	const auto* Pawn = Player ? Cast<APDCharacterBase>(Player->GetPawn()) : nullptr;
	return Raid && Raid->HasMatchStarted() && !Raid->HasMatchEnded() && Pawn && Pawn->IsAlive() &&
		!Player->IsInState(NAME_Spectating) ? Pawn : nullptr;
}

bool UPDRaidHUDWidget::ShowDamageDirection(const FVector2D& WorldDirection)
{
	const APDCharacterBase* Pawn = GetDamageDirectionPawn();
	if (!Pawn || WorldDirection.IsNearlyZero() || DamageDirectionDuration <= 0.f) return false;

	if (DamageDirectionPawn.Get() != Pawn)
	{
		DamageDirections.Reset();
		DamageDirectionPawn = Pawn;
	}
	const FVector2D Direction = WorldDirection.GetSafeNormal();
	DamageDirections.RemoveAll([&Direction](const FDamageDirection& Entry)
	{
		return FVector2D::DotProduct(Entry.WorldDirection, Direction) >= .966; // 15 degrees
	});
	if (DamageDirections.Num() == 8) DamageDirections.RemoveAt(0);
	DamageDirections.Add({Direction, DamageDirectionDuration});
	if (const TSharedPtr<SWidget> Widget = GetCachedWidget()) Widget->Invalidate(EInvalidateWidgetReason::Paint);
	return true;
}

void UPDRaidHUDWidget::AdvanceDamageDirections(float DeltaSeconds)
{
	if (DamageDirections.IsEmpty()) return;
	if (!DamageDirectionPawn.IsValid() || DamageDirectionPawn.Get() != GetDamageDirectionPawn())
	{
		DamageDirections.Reset();
		DamageDirectionPawn.Reset();
		return;
	}
	for (FDamageDirection& Entry : DamageDirections) Entry.Remaining -= DeltaSeconds;
	DamageDirections.RemoveAll([](const FDamageDirection& Entry) { return Entry.Remaining <= 0.f; });
}

int32 UPDRaidHUDWidget::NativePaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& CullingRect,
	FSlateWindowElementList& Elements, int32 Layer, const FWidgetStyle& WidgetStyle, bool bParentEnabled) const
{
	Layer = Super::NativePaint(Args, Geometry, CullingRect, Elements, Layer, WidgetStyle, bParentEnabled);
	Layer = PaintCompassDownedMarkers(Elements, Layer, WidgetStyle);
	if (!AllyMarkers.IsEmpty())
	{
		for (const FAllyMarker& Marker : AllyMarkers)
			PDAllyMarkerDrawing::Paint(Geometry, Elements, Layer + 1, Marker.Position, Marker.LifeState,
				WidgetStyle.GetColorAndOpacityTint(), 1.f, false);
		Layer += 2;
	}
	if (DamageDirections.IsEmpty() || !DamageDirectionPawn.IsValid() || DamageDirectionPawn.Get() != GetDamageDirectionPawn()) return Layer;

	const FVector2D Size = Geometry.GetLocalSize();
	const double ShortSide = FMath::Min(Size.X, Size.Y);
	if (ShortSide <= 1.0) return Layer;

	TRACE_CPUPROFILER_EVENT_SCOPE(PD_RaidHUD_DamageDirectionPaint);
	FVector ViewLocation;
	FRotator ViewRotation;
	GetOwningPlayer()->GetPlayerViewPoint(ViewLocation, ViewRotation);
	const double Yaw = FMath::DegreesToRadians(ViewRotation.Yaw);
	FVector2D Forward;
	FMath::SinCos(&Forward.Y, &Forward.X, Yaw);
	const FVector2D Right(-Forward.Y, Forward.X);
	const FVector2D Center = Size * .5;
	const double Radius = ShortSide * .09;
	const FPaintGeometry Paint = Geometry.ToPaintGeometry();
	const float StrokeWidth = FMath::Max(2.f, static_cast<float>(ShortSide * .0033));
	const double HalfWidth = ShortSide * .027;
	const double TipHeight = ShortSide * .007;
	const double WingDepth = ShortSide * .0038;
	constexpr double Samples[] = {-1.0, -.73, -.43, -.15, 0.0, .15, .43, .73, 1.0};
	const FLinearColor BaseColor = DamageDirectionColor * WidgetStyle.GetColorAndOpacityTint();
	const float FadeDuration = DamageDirectionDuration * .75f;
	for (const FDamageDirection& Entry : DamageDirections)
	{
		const double Side = FVector2D::DotProduct(Entry.WorldDirection, Right);
		const double Ahead = FVector2D::DotProduct(Entry.WorldDirection, Forward);
		const FVector2D Outward(Side, -Ahead);
		const FVector2D Across(-Outward.Y, Outward.X);
		const FVector2D Anchor = Center + Outward * Radius;
		// Give Slate its point buffer directly, avoiding the extra double-precision array and conversion pass.
		TArray<FVector2f> Points;
		Points.SetNumUninitialized(UE_ARRAY_COUNT(Samples));
		// The wings bend inward. The center rises toward the source as part of the same stroke.
		for (int32 Index = 0; Index < Points.Num(); ++Index)
		{
			const double Along = Samples[Index];
			const double Offset = Index == Points.Num() / 2 ? TipHeight : -WingDepth * FMath::Square(Along);
			Points[Index] = FVector2f(Anchor + Across * (HalfWidth * Along) + Outward * Offset);
		}
		const float Alpha = FMath::Clamp(Entry.Remaining / FadeDuration, 0.f, 1.f);
		FLinearColor Color = BaseColor;
		Color.A *= Alpha;
		FSlateDrawElement::MakeLines(Elements, Layer + 1, Paint, MoveTemp(Points), ESlateDrawEffect::None, Color, true, StrokeWidth);
	}
	return Layer + 1;
}

using namespace PDRaidHUDUMG;

void UPDRaidHUDWidget::BindReticleWidgets()
{
	CircularReticleImage = Find<UImage>(this, TEXT("Image_ShotgunReticle"));
	static constexpr const TCHAR* Names[] = {
		TEXT("Cross_0"), TEXT("Cross_1"), TEXT("Cross_2"), TEXT("Cross_3"),
		TEXT("CrossShadow_0"), TEXT("CrossShadow_1"), TEXT("CrossShadow_2"), TEXT("CrossShadow_3")
	};
	for (int32 Index = 0; Index < UE_ARRAY_COUNT(ReticleArms); ++Index)
	{
		UImage* Image = Find<UImage>(this, Names[Index]);
		FReticleArm& Arm = ReticleArms[Index];
		if (Arm.Image.Get() != Image)
		{
			Arm = Image ? FReticleArm{Image, Image->GetRenderTransform().Translation, Image->GetVisibility()} : FReticleArm{};
		}
	}
}

void UPDRaidHUDWidget::RefreshReticle(float DisplayHalfAngleDegrees, float DeltaSeconds, bool bCircular,
	bool bUseReferenceFOV, bool bHidden)
{
	UImage* CircleImage = CircularReticleImage.Get();
	if (bHidden)
	{
		// 조준경 조준선이 대신하는 동안 원형·선 십자선을 모두 숨기고, 다시 보일 때는 모인 상태에서 시작한다.
		Show(CircleImage, false);
		for (const FReticleArm& Arm : ReticleArms)
		{
			if (UImage* Image = Arm.Image.Get(); Image && Image->GetVisibility() != ESlateVisibility::Hidden)
			{
				Image->SetVisibility(ESlateVisibility::Hidden);
			}
		}
		DisplayedReticleSpread = 0.f;
		return;
	}
	bCircular = bCircular && CircleImage;
	const bool bShapeChanged = bCircular != (CircleImage && CircleImage->IsVisible());
	if (bCircular)
	{
		DisplayHalfAngleDegrees = 0.f;
	}
	// 발사 직후 빠르게 벌어지고, 조준이 안정되면 조금 더 천천히 모인다.
	const float ResponseSpeed = DisplayHalfAngleDegrees > DisplayedReticleSpread ? 32.f : 18.f;
	const float Alpha = DeltaSeconds > 0.f && !bShapeChanged ? 1.f - FMath::Exp(-ResponseSpeed * DeltaSeconds) : 1.f;
	DisplayedReticleSpread = FMath::Lerp(DisplayedReticleSpread, DisplayHalfAngleDegrees, Alpha);
	if (FMath::IsNearlyEqual(DisplayedReticleSpread, DisplayHalfAngleDegrees, .001f))
	{
		DisplayedReticleSpread = DisplayHalfAngleDegrees;
	}

	FVector2D SpreadOffset = FVector2D::ZeroVector;
	const ULocalPlayer* Player = GetOwningLocalPlayer();
	const UGameViewportClient* Viewport = Player ? Player->ViewportClient : nullptr;
	FSceneViewProjectionData Projection;
	if (!bCircular && DisplayedReticleSpread > 0.f && Viewport &&
		Player->GetProjectionData(Viewport->Viewport, Projection) && Projection.IsPerspectiveProjection())
	{
		const FIntRect& ViewRect = Projection.GetConstrainedViewRect();
		const double Radius = FMath::Tan(FMath::DegreesToRadians(static_cast<double>(DisplayedReticleSpread)));
		const float DPIScale = FMath::Max(UE_SMALL_NUMBER, UWidgetLayoutLibrary::GetViewportScale(Viewport));
		if (bUseReferenceFOV)
		{
			// 90도 기본 시야의 화면 배율로 표시해 견착 줌의 영향을 없앤다.
			SpreadOffset = FVector2D(FMath::Min(Radius, .9) * ViewRect.Width() * .5 / DPIScale);
		}
		else
		{
			SpreadOffset.X = FMath::Min(Radius * Projection.ProjectionMatrix.M[0][0], .9) * ViewRect.Width() * .5 / DPIScale;
			SpreadOffset.Y = FMath::Min(Radius * Projection.ProjectionMatrix.M[1][1], .9) * ViewRect.Height() * .5 / DPIScale;
		}
	}

	Show(CircleImage, bCircular);
	// 그림자도 같은 순서로 배치되어 해당 선의 이동과 가시성을 따른다.
	const FVector2D Offsets[] = {{-SpreadOffset.X, 0.}, {SpreadOffset.X, 0.}, {0., -SpreadOffset.Y}, {0., SpreadOffset.Y}};
	for (int32 Index = 0; Index < UE_ARRAY_COUNT(ReticleArms); ++Index)
	{
		const FReticleArm& Arm = ReticleArms[Index];
		if (UImage* Image = Arm.Image.Get())
		{
			const ESlateVisibility ArmVisibility = bCircular ? ESlateVisibility::Hidden : Arm.AuthoredVisibility;
			if (Image->GetVisibility() != ArmVisibility)
			{
				Image->SetVisibility(ArmVisibility);
			}
			if (bCircular) continue;
			const FVector2D Translation = Arm.AuthoredTranslation + Offsets[Index % UE_ARRAY_COUNT(Offsets)];
			if (!Image->GetRenderTransform().Translation.Equals(Translation))
			{
				Image->SetRenderTranslation(Translation);
			}
		}
	}
}

void UPDRaidHUDWidget::RefreshCombat(UPDRaidHUDViewModel& Data, const FGeometry& Geometry, float Scale, bool bPreview, float DeltaSeconds)
{
	if (!bPreview)
	{
		const UPDRaidHUDViewModel::FReticle Reticle = Data.GetReticle();
		RefreshReticle(Reticle.DisplayHalfAngleDegrees, DeltaSeconds, Reticle.bCircular, Reticle.bUseReferenceFOV, Reticle.bHidden);
	}

	if (auto* Kill = Find<UUserWidget>(this, TEXT("Hit_Kill")))
	{
		Show(Kill, KillFeedbackRemaining > 0.f);
		if (KillFeedbackRemaining > 0.f)
		{
			const float Remaining = FMath::Clamp(KillFeedbackRemaining / FMath::Max(UE_SMALL_NUMBER, KillFeedbackDuration), 0.f, 1.f);
			if (auto* Burst = Find<UImage>(Kill, TEXT("Image_KillBurst")))
			{
				if (auto* Material = Burst->GetDynamicMaterial())
					Material->SetScalarParameterValue(TEXT("KillProgress"), 1.f - Remaining);
			}
			FVector2D* Authored = AuthoredScales.Find(Kill);
			if (!Authored) Authored = &AuthoredScales.Add(Kill, Kill->GetRenderTransform().Scale);
			Kill->SetRenderScale(*Authored * FMath::Lerp(1.f, KillStartScale, Remaining));
			FLinearColor Color = KillMarkerColor; Color.A *= FMath::Min(1.f, KillFeedbackRemaining / FMath::Max(UE_SMALL_NUMBER, KillFadeSeconds));
			Kill->SetColorAndOpacity(Color);
		}
	}
	const auto MarkerColor = [this](EPDHitMarkerKind Kind)
	{
		return Kind == EPDHitMarkerKind::Head ? HeadshotMarkerColor : Kind == EPDHitMarkerKind::Blocked ? BlockedMarkerColor : HitMarkerColor;
	};
	const bool bHit = Data.HitFeedbackRemaining > 0.f;
	const EPDHitMarkerKind Kind = Data.HitMarkerKind;
	for (const auto& Part : { TPair<FName, EPDHitMarkerKind>(TEXT("Hit_Normal"), EPDHitMarkerKind::Penetrated),
		TPair<FName, EPDHitMarkerKind>(TEXT("Hit_Head"), EPDHitMarkerKind::Head),
		TPair<FName, EPDHitMarkerKind>(TEXT("Hit_Blocked"), EPDHitMarkerKind::Blocked) })
	{
		auto* Group = Find<UUserWidget>(this, *Part.Key.ToString());
		Show(Group, bHit && Kind == Part.Value);
		if (!Group || !bHit || Kind != Part.Value) continue;
		const float Progress = 1.f - Data.HitFeedbackRemaining / FMath::Max(UE_SMALL_NUMBER, GetHitMarkerSeconds(Kind));
		const float Pop = Kind == EPDHitMarkerKind::Blocked ? 1.f
			: 1.f + (Kind == EPDHitMarkerKind::Head ? HeadHitScaleBoost : NormalHitScaleBoost) * FMath::Sin(PI * FMath::Clamp(Progress, 0.f, 1.f));
		FVector2D* Authored = AuthoredScales.Find(Group);
		if (!Authored) Authored = &AuthoredScales.Add(Group, Group->GetRenderTransform().Scale);
		Group->SetRenderScale(*Authored * Pop);
		FLinearColor Color = MarkerColor(Kind);
		Color.A *= FMath::Min(1.f, Data.HitFeedbackRemaining / FMath::Max(UE_SMALL_NUMBER, HitFadeSeconds));
		Group->SetColorAndOpacity(Color);
	}

	auto* Canvas = Find<UCanvasPanel>(this, TEXT("Canvas_DamageNumbers"));
	if (!Canvas) return;
	const FVector2D Viewport = UWidgetLayoutLibrary::GetViewportSize(GetWorld());
	APlayerController* Owner = GetOwningPlayer();
	const int32 Count = !bPreview && Owner && DamageNumberClass && Viewport.X > 0.f && Viewport.Y > 0.f ? Data.DamageNumbers.Num() : 0;
	while (DamageNumberWidgets.Num() < Count)
	{
		auto* Number = CreateWidget<UUserWidget>(this, DamageNumberClass);
		if (!Number) break;
		auto* NumberSlot = Canvas->AddChildToCanvas(Number);
		NumberSlot->SetAutoSize(true);
		NumberSlot->SetAlignment(FVector2D(.5f, 1.f));
		DamageNumberWidgets.Add(Number);
	}
	FNumberFormattingOptions Decimal; Decimal.MinimumFractionalDigits = Decimal.MaximumFractionalDigits = 1;
	for (int32 I = 0; I < DamageNumberWidgets.Num(); ++I)
	{
		auto* Number = DamageNumberWidgets[I].Get();
		FVector2D Screen;
		const bool bProjected = I < Count && UGameplayStatics::ProjectWorldToScreen(Owner, Data.DamageNumbers[I].WorldLocation, Screen);
		Show(Number, bProjected);
		if (!bProjected) continue;
		const auto& Damage = Data.DamageNumbers[I];
		const float Age = 1.f - Damage.Remaining / FMath::Max(UE_SMALL_NUMBER,Damage.Duration);
		const FVector2D Local = Screen / Viewport * Geometry.GetLocalSize();
		if (auto* NumberSlot = Cast<UCanvasPanelSlot>(Number->Slot)) NumberSlot->SetPosition(Local - FVector2D(0.f, DamageNumberRise * Age * Scale));
		const FVector2D Authored = AuthoredScales.FindOrAdd(Number, Number->GetRenderTransform().Scale);
		Number->SetRenderScale(Authored * Scale);
		FLinearColor Color = MarkerColor(Damage.Kind);
		Color.A *= FMath::Clamp(Damage.Remaining / .25f, 0.f, 1.f);
		Number->SetColorAndOpacity(Color);
		for (const auto& Label : { TPair<FName, EPDHitMarkerKind>(TEXT("Text_Normal"), EPDHitMarkerKind::Penetrated),
			TPair<FName, EPDHitMarkerKind>(TEXT("Text_Head"), EPDHitMarkerKind::Head),
			TPair<FName, EPDHitMarkerKind>(TEXT("Text_Blocked"), EPDHitMarkerKind::Blocked) })
		{
			Text(Number, *Label.Key.ToString(), FText::AsNumber(Damage.Damage, &Decimal));
			Show(Number->GetWidgetFromName(Label.Key), Damage.Kind == Label.Value);
		}
	}
}
