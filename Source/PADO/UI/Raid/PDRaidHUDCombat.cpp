#include "UI/Raid/PDRaidHUDWidget.h"
#include "Blueprint/WidgetTree.h"
#include "Character/PDCharacterBase.h"
#include "Core/Raid/PDRaidGameState.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "SceneView.h"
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

bool UPDRaidHUDWidget::ShowAttackerMarker(const AActor* Attacker)
{
	const APDCharacterBase* Pawn = GetDamageDirectionPawn();
	return Pawn && AddAttackerMarker(*Pawn, Attacker);
}

bool UPDRaidHUDWidget::AddAttackerMarker(const APDCharacterBase& Viewer, const AActor* Attacker)
{
	if (!IsValid(Attacker) || Attacker == &Viewer || AttackerMarkerDuration <= 0.f) return false;
	if (AttackerMarkerPawn.Get() != &Viewer)
	{
		AttackerMarkers.Reset();
		AttackerMarkerPawn = &Viewer;
	}
	if (FAttackerMarker* Existing = AttackerMarkers.FindByPredicate([Attacker](const FAttackerMarker& Marker) { return Marker.Attacker.Get() == Attacker; }))
	{
		// 다시 맞으면 대기 시간을 처음부터 센다. 이미 본 적은 계속 본 것으로 둔다.
		Existing->Age = 0.f;
		Existing->OutOfSight = 0.f;
		return true;
	}
	// 자리가 없으면 시야에서 가장 오래 벗어나 있던 적을 뺀다. 모두 보이면 가장 오래전에 나를 맞힌 적을 뺀다.
	if (AttackerMarkers.Num() >= MaxAttackerMarkers)
	{
		int32 Drop = 0;
		for (int32 Index = 1; Index < AttackerMarkers.Num(); ++Index)
		{
			const FAttackerMarker& Candidate = AttackerMarkers[Index];
			const FAttackerMarker& Current = AttackerMarkers[Drop];
			if (Candidate.OutOfSight > Current.OutOfSight || (Candidate.OutOfSight == Current.OutOfSight && Candidate.Age > Current.Age)) Drop = Index;
		}
		AttackerMarkers.RemoveAt(Drop);
	}
	FAttackerMarker& Marker = AttackerMarkers.AddDefaulted_GetRef();
	Marker.Attacker = Attacker;
	return true;
}

void UPDRaidHUDWidget::AdvanceAttackerMarkers(float DeltaSeconds, const APDCharacterBase* Viewer)
{
	if (AttackerMarkers.IsEmpty()) return;
	if (!Viewer || AttackerMarkerPawn.Get() != Viewer)
	{
		AttackerMarkers.Reset();
		AttackerMarkerPawn.Reset();
		return;
	}
	for (FAttackerMarker& Marker : AttackerMarkers)
	{
		Marker.Age += DeltaSeconds;
		if (Marker.bInSight)
		{
			Marker.bSeen = true;
			Marker.OutOfSight = 0.f;
		}
		else Marker.OutOfSight += DeltaSeconds;
	}
	// 아직 못 본 적은 맞은 뒤 AttackerMarkerDuration까지 기다리고, 본 적은 시야 밖에 유예 시간보다 오래 있으면 지운다.
	AttackerMarkers.RemoveAll([this](const FAttackerMarker& Marker)
	{
		const float Limit = Marker.bSeen ? AttackerMarkerLostSightGrace : AttackerMarkerDuration;
		return Marker.bExpired || !Marker.Attacker.IsValid() || (!Marker.bInSight && Marker.OutOfSight >= Limit);
	});
}

void UPDRaidHUDWidget::RefreshAttackerMarkerWidgets()
{
	// 표식 모양은 AttackerMarkerClass WBP가 정한다. 여기서는 루트 캔버스에 필요한 만큼 만들어 두고 위치·튀어나오는 크기·색만 바꾼다.
	// 색은 WBP_RaidHUD의 EnemyMarkerUnawareColor(나를 모르는 적)와 EnemyMarkerCombatColor(나와 싸우는 적)를 쓴다.
	auto* Canvas = WidgetTree ? Cast<UCanvasPanel>(WidgetTree->RootWidget) : nullptr;
	// 아래 가운데(삼각형 꼭짓점)가 적 머리 위 점에 오게 한다.
	FillPartPool(AttackerMarkerWidgets, AttackerMarkerClass, Canvas, EnemyMarkers.Num(), FAnchors(0.f), FVector2D(.5f, 1.f), 19);
	for (int32 Index = 0; Index < AttackerMarkerWidgets.Num(); ++Index)
	{
		UUserWidget* Widget = AttackerMarkerWidgets[Index].Get();
		if (!Widget) continue;
		const FEnemyMarker* Marker = Index < EnemyMarkers.Num() ? &EnemyMarkers[Index] : nullptr;
		PDRaidHUDUMG::Show(Widget, Marker != nullptr);
		if (!Marker) continue;
		if (auto* MarkerSlot = Cast<UCanvasPanelSlot>(Widget->Slot); MarkerSlot && !MarkerSlot->GetPosition().Equals(Marker->Position))
			MarkerSlot->SetPosition(Marker->Position);
		const FVector2D Authored = AuthoredScales.FindOrAdd(Widget, Widget->GetRenderTransform().Scale);
		Widget->SetRenderScale(Authored * Marker->Pop);
		Widget->SetColorAndOpacity(Marker->bCombat ? EnemyMarkerCombatColor : EnemyMarkerUnawareColor);
	}
}

void UPDRaidHUDWidget::RefreshDamageDirectionWidgets(const FGeometry& Geometry)
{
	// 꺾쇠 모양·굵기·테두리는 DamageDirectionClass WBP가 정한다. 여기서는 조준점 둘레 자리·회전·크기·투명도만 바꾼다.
	auto* Canvas = WidgetTree ? Cast<UCanvasPanel>(WidgetTree->RootWidget) : nullptr;
	const bool bCurrent = DamageDirectionPawn.IsValid() && DamageDirectionPawn.Get() == GetDamageDirectionPawn();
	const FVector2D Size = Geometry.GetLocalSize();
	const double ShortSide = FMath::Min(Size.X, Size.Y);
	const int32 Wanted = bCurrent && ShortSide > 1.0 ? DamageDirections.Num() : 0;
	FillPartPool(DamageDirectionWidgets, DamageDirectionClass, Canvas, Wanted, FAnchors(0.f), FVector2D(.5f, .5f), 18);
	if (DamageDirectionWidgets.IsEmpty()) return;

	FVector2D Forward(1.0, 0.0);
	if (Wanted > 0)
	{
		FVector ViewLocation;
		FRotator ViewRotation;
		GetOwningPlayer()->GetPlayerViewPoint(ViewLocation, ViewRotation);
		FMath::SinCos(&Forward.Y, &Forward.X, FMath::DegreesToRadians(ViewRotation.Yaw));
	}
	const FVector2D Right(-Forward.Y, Forward.X);
	const FVector2D Center = Size * .5;
	// 시선 밖에서도 읽히도록 조준점에서 화면 짧은 변의 13%만큼 떨어뜨린다. WBP는 1080 높이 기준 크기다.
	const double BaseRadius = ShortSide * .13;
	const float ScreenScale = static_cast<float>(ShortSide / 1080.0);
	const float FadeDuration = DamageDirectionDuration * .6f;
	// 처음 맞은 순간 바깥으로 살짝 튀었다가 제자리로 돌아오는 시간(초).
	constexpr float PopSeconds = .14f;
	for (int32 Index = 0; Index < DamageDirectionWidgets.Num(); ++Index)
	{
		UUserWidget* Widget = DamageDirectionWidgets[Index].Get();
		if (!Widget) continue;
		const bool bShow = Index < Wanted;
		PDRaidHUDUMG::Show(Widget, bShow);
		if (!bShow) continue;
		const FDamageDirection& Entry = DamageDirections[Index];
		const double Side = FVector2D::DotProduct(Entry.WorldDirection, Right);
		const double Ahead = FVector2D::DotProduct(Entry.WorldDirection, Forward);
		const FVector2D Outward(Side, -Ahead);
		const float Age = DamageDirectionDuration - Entry.Remaining;
		const float Pop = 1.f + .18f * (1.f - FMath::Clamp(Age / PopSeconds, 0.f, 1.f));
		if (auto* PartSlot = Cast<UCanvasPanelSlot>(Widget->Slot)) PartSlot->SetPosition(Center + Outward * (BaseRadius * Pop));
		// 위를 향한 꺾쇠를 맞은 쪽으로 돌린다. 화면 아래가 +Y라 시계 방향 각도다.
		Widget->SetRenderTransformAngle(static_cast<float>(FMath::RadiansToDegrees(FMath::Atan2(Outward.X, -Outward.Y))));
		const FVector2D Authored = AuthoredScales.FindOrAdd(Widget, Widget->GetRenderTransform().Scale);
		Widget->SetRenderScale(Authored * (ScreenScale * Pop));
		FLinearColor Color = DamageDirectionColor;
		Color.A *= FMath::Clamp(Entry.Remaining / FadeDuration, 0.f, 1.f);
		Widget->SetColorAndOpacity(Color);
	}
}

void UPDRaidHUDWidget::RefreshAllyMarkerWidgets()
{
	// 기절·사망 그림은 AllyMarkerClass WBP의 Image_Downed, Image_Dead가 정한다. 여기서는 자리와 어느 쪽을 보일지만 정한다.
	auto* Canvas = WidgetTree ? Cast<UCanvasPanel>(WidgetTree->RootWidget) : nullptr;
	FillPartPool(AllyMarkerWidgets, AllyMarkerClass, Canvas, AllyMarkers.Num(), FAnchors(0.f), FVector2D(.5f, .5f), 18);
	for (int32 Index = 0; Index < AllyMarkerWidgets.Num(); ++Index)
	{
		UUserWidget* Widget = AllyMarkerWidgets[Index].Get();
		if (!Widget) continue;
		const FAllyMarker* Marker = AllyMarkers.IsValidIndex(Index) ? &AllyMarkers[Index] : nullptr;
		PDRaidHUDUMG::Show(Widget, Marker != nullptr);
		if (!Marker) continue;
		if (auto* PartSlot = Cast<UCanvasPanelSlot>(Widget->Slot)) PartSlot->SetPosition(Marker->Position);
		const bool bDead = Marker->LifeState == EPDLifeState::Dead;
		PDRaidHUDUMG::Show(PDRaidHUDUMG::Find<UWidget>(Widget, TEXT("Image_Downed")), !bDead);
		PDRaidHUDUMG::Show(PDRaidHUDUMG::Find<UWidget>(Widget, TEXT("Image_Dead")), bDead);
	}
}

void UPDRaidHUDWidget::FillPartPool(TArray<TObjectPtr<UUserWidget>>& Pool, TSubclassOf<UUserWidget> Class, UCanvasPanel* Canvas, int32 Count,
	const FAnchors& Anchors, const FVector2D& Alignment, int32 ZOrder)
{
	if (!Class || !Canvas) return;
	while (Pool.Num() < Count)
	{
		auto* Part = CreateWidget<UUserWidget>(this, Class);
		if (!Part) return;
		auto* PartSlot = Canvas->AddChildToCanvas(Part);
		PartSlot->SetAnchors(Anchors);
		PartSlot->SetAutoSize(true);
		PartSlot->SetAlignment(Alignment);
		PartSlot->SetZOrder(ZOrder);
		Part->SetVisibility(ESlateVisibility::Collapsed);
		Pool.Add(Part);
	}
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

void UPDRaidHUDWidget::RefreshShotObstructionMarker(bool bShow, const FVector& WorldLocation, const FGeometry& Geometry)
{
	// 표식 모양·색·크기는 ShotObstructionMarkerClass WBP가 정한다. 여기서는 탄이 막히는 곳의 화면 자리에 놓기만 한다.
	auto* Canvas = WidgetTree ? Cast<UCanvasPanel>(WidgetTree->RootWidget) : nullptr;
	const FVector2D Viewport = UWidgetLayoutLibrary::GetViewportSize(GetWorld());
	FVector2D Screen = FVector2D::ZeroVector;
	bShow = bShow && Viewport.X > 0.f && Viewport.Y > 0.f && UGameplayStatics::ProjectWorldToScreen(GetOwningPlayer(), WorldLocation, Screen);
	FillPartPool(ShotObstructionMarkerWidgets, ShotObstructionMarkerClass, Canvas, bShow ? 1 : 0, FAnchors(0.f), FVector2D(.5f, .5f), 19);
	UUserWidget* Marker = ShotObstructionMarkerWidgets.IsEmpty() ? nullptr : ShotObstructionMarkerWidgets[0].Get();
	Show(Marker, bShow);
	if (!Marker || !bShow) return;
	const FVector2D Local = Screen / Viewport * Geometry.GetLocalSize();
	if (auto* MarkerSlot = Cast<UCanvasPanelSlot>(Marker->Slot)) MarkerSlot->SetPosition(Local);
}

void UPDRaidHUDWidget::RefreshCombat(UPDRaidHUDViewModel& Data, const FGeometry& Geometry, float Scale, bool bPreview, float DeltaSeconds)
{
	if (!bPreview)
	{
		const UPDRaidHUDViewModel::FReticle Reticle = Data.GetReticle();
		RefreshReticle(Reticle.DisplayHalfAngleDegrees, DeltaSeconds, Reticle.bCircular, Reticle.bUseReferenceFOV, Reticle.bHidden);
		RefreshShotObstructionMarker(Reticle.bShotObstructed && Reticle.ShotObstructionDistance <= ShotObstructionMarkerMaxDistance,
			Reticle.ShotObstructionLocation, Geometry);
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
