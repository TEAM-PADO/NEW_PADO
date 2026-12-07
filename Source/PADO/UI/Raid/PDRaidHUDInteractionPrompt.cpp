// Copyright PADO. All Rights Reserved.

#include "UI/Raid/PDRaidHUDWidget.h"

#include "Camera/PlayerCameraManager.h"
#include "CollisionQueryParams.h"
#include "Character/PDCharacterBase.h"
#include "AI/PDAICharacterBase.h"
#include "Character/PDHealthComponent.h"
#include "EngineUtils.h"
#include "GameFramework/Character.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/TextBlock.h"
#include "Core/Raid/PDCaveChargePoint.h"
#include "Core/Raid/PDFieldExitGate.h"
#include "Core/Raid/PDRaidGameState.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "Interaction/Component/PDInteractionComponent.h"
#include "Interaction/Door/PDDoorActor.h"
#include "Settings/PDGameUserSettings.h"
#include "Tutorial/PDTutorialSubsystem.h"
#include "Inventory/Loot/PDCorpseLootComponent.h"
#include "Inventory/Loot/PDLootBoxActor.h"
#include "Inventory/Loot/PDLootContainerComponent.h"
#include "Item/Definition/PDItemDefinition.h"
#include "Item/PDWorldItemActor.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "UI/Inventory/PDInventoryUIUtils.h"
#include "UI/NPC/Widget/PDInteractionPromptWidget.h"
#include "UI/PDUISubsystem.h"
#include "UI/PDUISettings.h"

namespace
{
	bool HasWorldPromptSight(const UWorld& World, const AActor& Viewer, const FVector& Eye, const AActor& Target, const FVector& Anchor)
	{
		FCollisionQueryParams Params(SCENE_QUERY_STAT(PDWorldPromptVisibility), false, &Viewer);
		Params.AddIgnoredActor(&Target);
		return !World.LineTraceTestByChannel(Eye, Anchor, ECC_Visibility, Params);
	}

	/** 적 표식을 놓을 머리 위 점. 앉으면 캡슐이 줄어 몸보다 낮아지므로 머리 뼈가 있으면 그 위를 쓴다. */
	FVector EnemyMarkerAnchor(const AActor& Enemy)
	{
		FVector Anchor = Enemy.GetActorLocation() + FVector(0.f, 0.f, Enemy.GetSimpleCollisionHalfHeight() + 30.f);
		if (const auto* Body = Cast<ACharacter>(&Enemy); Body && Body->GetMesh())
		{
			static const FName HeadBone(TEXT("head"));
			if (Body->GetMesh()->DoesSocketExist(HeadBone)) Anchor = Body->GetMesh()->GetSocketLocation(HeadBone) + FVector(0.f, 0.f, 35.f);
		}
		return Anchor;
	}

	/** 머리나 몸 가운데 중 한 곳이라도 보이면 보인다. 벽 뒤 적은 안 보인다. 덤불은 시야선을 막지 않아 덤불 속 적은 보인다. */
	bool HasBodySight(const UWorld& World, const AActor& Viewer, const FVector& Eye, const AActor& Target)
	{
		const FVector Origin = Target.GetActorLocation();
		return HasWorldPromptSight(World, Viewer, Eye, Target, Origin + FVector(0.f, 0.f, Target.GetSimpleCollisionHalfHeight() * .8f))
			|| HasWorldPromptSight(World, Viewer, Eye, Target, Origin);
	}
}

struct UPDRaidHUDWidget::FWorldPromptView
{
	const APlayerController* Player = nullptr;
	APDCharacterBase* Character = nullptr;
	const UWorld* World = nullptr;
	const APDRaidGameState* Raid = nullptr;
	FVector Eye = FVector::ZeroVector;
	FVector2D Size = FVector2D::ZeroVector;
	FVector2D PlayerSize = FVector2D::ZeroVector;
	FVector2D ViewportOrigin = FVector2D::ZeroVector;

	bool IsValid() const { return PlayerSize.GetMin() > 0.f && Size.GetMin() > 0.f; }

	bool Project(const FVector& Anchor, FVector2D& OutPosition) const
	{
		FVector2D ScreenPosition;
		if (!Player->ProjectWorldLocationToScreen(Anchor, ScreenPosition)) return false;
		// Convert from physical pixels to this local player's HUD geometry.
		const FVector2D Position = (ScreenPosition - ViewportOrigin) / PlayerSize * Size;
		if (Position.X < 0.f || Position.Y < 0.f || Position.X >= Size.X || Position.Y >= Size.Y) return false;
		OutPosition = Position;
		return true;
	}
};

void UPDRaidHUDWidget::RefreshWorldPrompts(const FGeometry& Geometry, float DeltaSeconds)
{
	FWorldPromptView View;
	View.World = GetWorld();
	View.Raid = View.World ? View.World->GetGameState<APDRaidGameState>() : nullptr;
	View.Player = GetOwningPlayer();
	View.Character = View.Player ? Cast<APDCharacterBase>(View.Player->GetPawn()) : nullptr;
	const auto* LocalPlayer = View.Player ? View.Player->GetLocalPlayer() : nullptr;
	const auto* UI = LocalPlayer ? LocalPlayer->GetSubsystem<UPDUISubsystem>() : nullptr;
	const FName MenuMap = GetDefault<UPDUISettings>()->MainMenuMap;
	if (View.World && LocalPlayer && View.Player->IsLocalController() && View.Player->PlayerCameraManager
		&& View.Character && View.Character->IsAlive() && (!UI || !UI->IsWindowOpen())
		&& (!View.Raid || (View.Raid->HasMatchStarted() && !View.Raid->HasMatchEnded()))
		&& (MenuMap.IsNone() || !View.World->GetMapName().EndsWith(MenuMap.ToString())))
	{
		int32 Width = 0, Height = 0;
		View.Player->GetViewportSize(Width, Height);
		const FVector2D ViewportSize(Width, Height);
		View.PlayerSize = ViewportSize * FVector2D(LocalPlayer->Size);
		View.ViewportOrigin = ViewportSize * FVector2D(LocalPlayer->Origin);
		View.Size = Geometry.GetLocalSize();
		View.Eye = View.Player->PlayerCameraManager->GetCameraLocation();
	}

	if (View.IsValid() && View.Raid)
	{
		RefreshAllyMarkers(*View.Raid, *View.Character, View.Eye, [&View](const FVector& Anchor, FVector2D& Position)
		{
			return View.Project(Anchor, Position);
		});
	}
	else AllyMarkers.Reset();
	RefreshAllyMarkerWidgets();
	// 옵션에서 적 표식을 끄면 시야 검사도 하지 않고 표식을 모두 숨긴다. 나를 쏜 적 기억은 남겨 다시 켜면 이어서 보인다.
	const UPDGameUserSettings* UserSettings = UPDGameUserSettings::Get();
	const bool bEnemyMarkersOn = !UserSettings || UserSettings->IsEnemyMarkersEnabled();
	if (View.IsValid() && bEnemyMarkersOn)
	{
		RefreshAttackerMarkers(*View.Character, View.Eye, [&View](const FVector& Anchor, FVector2D& Position)
		{
			return View.Project(Anchor, Position);
		});
	}
	else
	{
		for (FAttackerMarker& Marker : AttackerMarkers) Marker.bVisible = Marker.bInSight = false;
	}
	if (View.IsValid() && bEnemyMarkersOn)
	{
		RefreshEnemyMarkers(*View.Character, View.Eye, [&View](const FVector& Anchor, FVector2D& Position)
		{
			return View.Project(Anchor, Position);
		});
	}
	else EnemyMarkers.Reset();
	RefreshAttackerMarkerWidgets();
	RefreshLootPrompt(View, DeltaSeconds);
	RefreshTeammateName(View);
}

void UPDRaidHUDWidget::RefreshTeammateName(const FWorldPromptView& View)
{
	auto* NameSlot = TeammateName ? Cast<UCanvasPanelSlot>(TeammateName->Slot) : nullptr;
	if (!NameSlot) return;
	const auto Hide = [this] { TeammateName->SetVisibility(ESlateVisibility::Collapsed); };
	if (!View.IsValid() || !View.Raid)
	{
		Hide();
		return;
	}

	const FVector2D Center = View.Size * .5;
	double Closest = FMath::Square(View.Size.GetMin() * .065);
	const APlayerState* Selected = nullptr;
	FVector2D LabelPosition = FVector2D::ZeroVector;
	for (const FPDRaidParticipant& Member : View.Raid->GetRaidParticipants())
	{
		const APlayerState* State = Member.PlayerState;
		const auto* Teammate = State ? Cast<APDCharacterBase>(State->GetPawn()) : nullptr;
		if (!Teammate || Teammate == View.Character || Member.bLeaving || Teammate->IsHidden() || State->GetPlayerName().IsEmpty()) continue;
		const UPDHealthComponent* Life = Teammate->GetHealthComponent();
		if (Life && !Life->IsAlive() && !Life->IsDowned()) continue;
		if (AllyMarkers.ContainsByPredicate([Teammate](const FAllyMarker& Marker) { return Marker.Body.Get() == Teammate; })) continue;
		const FVector Origin = Teammate->GetActorLocation();
		if (FVector::DistSquared(View.Eye, Origin) > FMath::Square(3500.f)) continue;

		const float HalfHeight = Teammate->GetSimpleCollisionHalfHeight();
		const FVector Head = Origin + FVector(0.f, 0.f, HalfHeight);
		FVector2D Body, AboveHead;
		if (!View.Project(Origin + FVector(0.f, 0.f, HalfHeight * .45f), Body)
			|| !View.Project(Head + FVector(0.f, 0.f, 10.f), AboveHead)) continue;
		const double Distance = FVector2D::DistSquared(Center, Body);
		if (Distance >= Closest) continue;
		if (!HasWorldPromptSight(*View.World, *View.Character, View.Eye, *Teammate, Head)) continue;
		Selected = State;
		Closest = Distance;
		LabelPosition = AboveHead;
	}
	if (!Selected)
	{
		Hide();
		return;
	}
	const FString& Name = Selected->GetPlayerName();
	if (TeammateName->GetText().ToString() != Name) TeammateName->SetText(FText::AsCultureInvariant(Name));
	NameSlot->SetPosition(LabelPosition);
	TeammateName->SetVisibility(ESlateVisibility::HitTestInvisible);
}

void UPDRaidHUDWidget::RefreshAllyMarkers(const APDRaidGameState& Raid, const APDCharacterBase& Viewer, const FVector& Eye,
	TFunctionRef<bool(const FVector&, FVector2D&)> ProjectPosition)
{
	AllyMarkers.Reset();
	const APlayerState* ViewerState = Viewer.GetPlayerState();
	if (!ViewerState || AllyMarkerPreviewDistance <= 0.f) return;
	for (const FPDRaidMapPosition& Position : Raid.GetRaidMapPositions())
	{
		if (!IsValid(Position.PlayerState) || Position.PlayerState == ViewerState) continue;
		const auto* Body = Position.Corpse ? Position.Corpse.Get() : Cast<APDCharacterBase>(Position.PlayerState->GetPawn());
		if (!IsValid(Body) || Body == &Viewer || Body->IsHidden()) continue;
		const auto* Health = Body->GetHealthComponent();
		if (!Health || Health->IsAlive()) continue;

		const auto* CorpseLoot = Body->GetCorpseLootComponent();
		const bool bDead = Health->IsDead();
		const FVector Location = bDead && CorpseLoot && CorpseLoot->IsCorpse() ? CorpseLoot->GetAccessLocation() : Body->GetActorLocation();
		if (FVector::DistSquared(Viewer.GetActorLocation(), Location) > FMath::Square(AllyMarkerPreviewDistance)) continue;

		const FVector Anchor = Location + FVector(0.f, 0.f, bDead ? 42.f : Body->GetSimpleCollisionHalfHeight() + 10.f);
		FVector2D ScreenPosition;
		if (!ProjectPosition(Anchor, ScreenPosition)) continue;
		if (!HasWorldPromptSight(*Raid.GetWorld(), Viewer, Eye, *Body, Anchor)) continue;
		AllyMarkers.Add({Body, ScreenPosition, Health->GetLifeState()});
	}
}

void UPDRaidHUDWidget::RefreshAttackerMarkers(const APDCharacterBase& Viewer, const FVector& Eye,
	TFunctionRef<bool(const FVector&, FVector2D&)> ProjectPosition)
{
	const UWorld* World = Viewer.GetWorld();
	for (FAttackerMarker& Marker : AttackerMarkers)
	{
		Marker.bVisible = false;
		Marker.bInSight = false;
		const AActor* Attacker = Marker.Attacker.Get();
		if (!World || !Attacker || Attacker->IsHidden()) continue;
		if (const auto* Character = Cast<APDCharacterBase>(Attacker); Character && !Character->IsAlive())
		{
			// 쓰러뜨린 적의 표식은 바로 지운다.
			Marker.bExpired = true;
			continue;
		}
		const FVector Origin = Attacker->GetActorLocation();
		const FVector Anchor = EnemyMarkerAnchor(*Attacker);
		// 화면 밖에 있으면 시야 밖이다.
		if (!ProjectPosition(Anchor, Marker.Position)) continue;
		// 머리나 몸 가운데 중 한 곳이라도 보여야 한다. 벽 뒤 적은 시야 밖이다. 덤불은 시야선을 막지 않아 덤불 속 적은 보인다.
		Marker.bInSight = HasBodySight(*World, Viewer, Eye, *Attacker);
		// 너무 가까운 적은 시야 안으로 쳐서 표식을 유지하지만, 머리를 가리지 않게 그리지는 않는다.
		Marker.bVisible = Marker.bInSight && FVector::DistSquared(Eye, Origin) >= FMath::Square(AttackerMarkerMinDistance);
	}
}

void UPDRaidHUDWidget::RefreshEnemyMarkers(const APDCharacterBase& Viewer, const FVector& Eye,
	TFunctionRef<bool(const FVector&, FVector2D&)> ProjectPosition)
{
	EnemyMarkers.Reset();
	const UWorld* World = Viewer.GetWorld();
	if (!World) return;
	const double MinDistanceSquared = FMath::Square(AttackerMarkerMinDistance);
	// 1) 나를 맞힌 적: RefreshAttackerMarkers가 보인다고 정한 것만. 처음 맞은 순간 튀어나오는 크기를 함께 넘긴다.
	constexpr float PopSeconds = .14f;
	for (const FAttackerMarker& Marker : AttackerMarkers)
	{
		if (!Marker.bVisible || !Marker.Attacker.IsValid()) continue;
		FEnemyMarker& Entry = EnemyMarkers.AddDefaulted_GetRef();
		Entry.Enemy = Marker.Attacker;
		Entry.Position = Marker.Position;
		Entry.Pop = 1.f + .4f * (1.f - FMath::Clamp(Marker.Age / PopSeconds, 0.f, 1.f));
		Entry.bCombat = true;
		Entry.DistanceSquared = FVector::DistSquared(Eye, Marker.Attacker->GetActorLocation());
	}
	// 2) 맞지 않았어도 실제로 보이는 적. 시선 검사는 가까운 적부터 0.1초마다 한다.
	if (EnemyMarkerMaxDistance > 0.f)
	{
		const double Now = World->GetTimeSeconds();
		const double MaxDistanceSquared = FMath::Square(EnemyMarkerMaxDistance);
		if (Now >= NextEnemySightScan)
		{
			NextEnemySightScan = Now + .1;
			TArray<TPair<double, const APDAICharacterBase*>, TInlineAllocator<32>> Candidates;
			for (TActorIterator<APDAICharacterBase> It(const_cast<UWorld*>(World)); It; ++It)
			{
				const APDAICharacterBase* Enemy = *It;
				if (!IsValid(Enemy) || Enemy->IsHidden() || !Enemy->IsAlive()) continue;
				const double DistanceSquared = FVector::DistSquared(Eye, Enemy->GetActorLocation());
				if (DistanceSquared < MinDistanceSquared || DistanceSquared > MaxDistanceSquared) continue;
				FVector2D Unused;
				if (!ProjectPosition(EnemyMarkerAnchor(*Enemy), Unused)) continue;
				Candidates.Emplace(DistanceSquared, Enemy);
			}
			Candidates.Sort([](const auto& A, const auto& B) { return A.Key < B.Key; });
			int32 Seen = 0;
			for (const auto& Candidate : Candidates)
			{
				if (Seen >= EnemyMarkerMaxCount * 2) break;
				if (!HasBodySight(*World, Viewer, Eye, *Candidate.Value)) continue;
				SightedEnemies.Add(Candidate.Value, Now);
				++Seen;
			}
		}
		// 기둥·난간 같은 얇은 가림에 깜빡이지 않도록 AttackerMarkerLostSightGrace만큼은 마지막으로 본 것으로 둔다.
		for (auto It = SightedEnemies.CreateIterator(); It; ++It)
		{
			const auto* Enemy = Cast<APDAICharacterBase>(It.Key().Get());
			if (!Enemy || !Enemy->IsAlive() || Now - It.Value() > AttackerMarkerLostSightGrace)
			{
				It.RemoveCurrent();
				continue;
			}
			if (EnemyMarkers.ContainsByPredicate([Enemy](const FEnemyMarker& Entry) { return Entry.Enemy.Get() == Enemy; })) continue;
			const double DistanceSquared = FVector::DistSquared(Eye, Enemy->GetActorLocation());
			if (DistanceSquared < MinDistanceSquared || DistanceSquared > MaxDistanceSquared) continue;
			FEnemyMarker Entry;
			if (!ProjectPosition(EnemyMarkerAnchor(*Enemy), Entry.Position)) continue;
			Entry.Enemy = Enemy;
			Entry.bCombat = Enemy->IsEngagedWith(&Viewer);
			Entry.DistanceSquared = DistanceSquared;
			EnemyMarkers.Add(Entry);
		}
	}
	// 싸우는 중인 적을 먼저, 그다음 가까운 적을 남긴다.
	EnemyMarkers.Sort([](const FEnemyMarker& A, const FEnemyMarker& B)
	{
		return A.bCombat != B.bCombat ? A.bCombat : A.DistanceSquared < B.DistanceSquared;
	});
	if (EnemyMarkers.Num() > EnemyMarkerMaxCount) EnemyMarkers.SetNum(EnemyMarkerMaxCount);
}

void UPDRaidHUDWidget::HideLootPrompt()
{
	LootPromptTarget.Reset();
	LootPromptName = FText::GetEmpty();
	LootPromptAction = FText::GetEmpty();
	if (LootPrompt && LootPrompt->GetVisibility() != ESlateVisibility::Collapsed)
	{
		LootPrompt->SetName(FText::GetEmpty());
		LootPrompt->SetPrompt(FText::GetEmpty(), false);
		LootPrompt->SetVisibility(ESlateVisibility::Collapsed);
	}
}

void UPDRaidHUDWidget::RefreshLootPrompt(const FWorldPromptView& View, float DeltaSeconds)
{
	auto* Character = View.Character;
	const auto* Interaction = Character ? Character->GetInteractionComponent() : nullptr;
	if (!View.IsValid() || !LootPrompt || !Interaction)
	{
		LootPromptRefreshRemaining = 0.f;
		HideLootPrompt();
		return;
	}

	constexpr float RefreshInterval = 1.f / 30.f;
	LootPromptRefreshRemaining -= DeltaSeconds;
	const bool bRefreshTarget = LootPromptRefreshRemaining <= UE_KINDA_SMALL_NUMBER || LootPromptTarget.IsStale() || LootPromptPawn.Get() != Character;
	LootPromptPawn = Character;
	FVector2D Position = FVector2D::ZeroVector;
	if (!bRefreshTarget)
	{
		if (!LootPromptTarget.IsValid()) return;
		// Follow camera and actor movement each frame without repeating overlap and visibility queries.
		if (View.Project(LootPromptTarget->GetActorLocation() + LootPromptAnchorOffset, Position)) PositionLootPrompt(Position, View.Size);
		else HideLootPrompt();
		return;
	}

	TRACE_CPUPROFILER_EVENT_SCOPE(PD_RaidHUD_LootPromptTarget);
	LootPromptRefreshRemaining = RefreshInterval;
	AActor* Target = nullptr;
	UPrimitiveComponent* AimedComponent = nullptr;
	const bool bHasTarget = Interaction->FindInteractionTarget(Target, AimedComponent);
	const auto* Gate = Cast<APDFieldExitGate>(Target);
	const auto* ChargePoint = Cast<APDCaveChargePoint>(Target);
	// The gate's CanInteract has already checked the offset console that E will use.
	// 문·시체처럼 기준점이 바닥에 있는 대상은 기준점까지의 시선이 바닥에 막힌다. 그때는 실제로 잡힌 컴포넌트의 가운데로 다시 본다.
	const bool bReady = bHasTarget && (Gate || Interaction->CanReachTarget(Target)
		|| (AimedComponent && Interaction->CanReachTargetComponent(AimedComponent, AimedComponent->Bounds.Origin)));
	FVector VisibleAnchor = FVector::ZeroVector;
	FText Name, Action;
	const auto ProjectAnchor = [&](AActor* Candidate, const FVector& Anchor)
	{
		FVector2D CandidatePosition;
		if (!View.Project(Anchor, CandidatePosition) || !HasWorldPromptSight(*View.World, *Character, View.Eye, *Candidate, Anchor)) return false;
		VisibleAnchor = Anchor;
		Position = CandidatePosition;
		return true;
	};
	const auto ProjectLoot = [&](AActor* Candidate, UPrimitiveComponent* Component)
	{
		const auto* Item = Cast<APDWorldItemActor>(Candidate);
		const auto* Box = Cast<APDLootBoxActor>(Candidate);
		// 문도 상자와 같은 안내를 쓴다. 잠긴 문은 "잠김"으로 알린다(여는 동작·덜컹거림은 문이 맡는다).
		const auto* Door = Cast<APDDoorActor>(Candidate);
		if (!Item && !Box && !Door && !Candidate->FindComponentByClass<UPDCorpseLootComponent>()) return false;
		if (!bReady && Interaction->GetDistanceToTarget(Candidate) <= Interaction->GetInteractionReach()) return false;
		if (!bReady && !Item && !Box && AllyMarkers.ContainsByPredicate([Candidate](const FAllyMarker& Marker)
			{ return Marker.Body.Get() == Candidate && Marker.LifeState == EPDLifeState::Dead; })) return false;

		const UPDCorpseLootComponent* Corpse = nullptr;
		if (Item)
		{
			if (!Item->CanBePickedUp()) return false;
		}
		else
		{
			FPDInteractionContextStruct Context;
			Context.Instigator = Character;
			Context.AimedComponent = Component;
			const UObject* Interactable = UPDInteractionComponent::FindInteractable(Candidate, Context);
			Corpse = Cast<UPDCorpseLootComponent>(Interactable);
			if (Box || Door ? Interactable != Candidate : (!Corpse || Corpse->GetContainer().IsEmpty())) return false;
		}

		FVector Anchor;
		if (Corpse)
		{
			Anchor = Corpse->GetAccessLocation() + FVector(0.f, 0.f, 18.f);
		}
		else if (Door)
		{
			// 문짝과 문틀을 합친 가운데에 둔다.
			FVector Extent;
			Candidate->GetActorBounds(true, Anchor, Extent);
		}
		else
		{
			FVector Center, Extent;
			Candidate->GetActorBounds(true, Center, Extent);
			Anchor = Center + FVector(0.f, 0.f, Extent.Z + 18.f);
		}
		// 땅에 누운 시체는 기준점이 지면과 붙어 작은 둔덕에도 가린다. 조금 높인 점도 본다.
		if (!ProjectAnchor(Candidate, Anchor) && !(Corpse && ProjectAnchor(Candidate, Anchor + FVector(0.f, 0.f, 50.f))))
		{
			return false;
		}
		if (!bReady) return true;

		if (Item)
		{
			const auto Instance = Item->GetItemInstance();
			Name = PDInventoryUI::GetDisplayName(Item->GetItemDefinition(), Instance);
			FFormatNamedArguments Args;
			Args.Add(TEXT("Count"), FText::AsNumber(Instance.Quantity));
			Action = FText::Format(UPDInteractionPromptWidget::Text(TEXT("Prompt.Pickup")), Args);
		}
		else if (Box)
		{
			// 상자 종류가 많아 이름(수납장·공구함 등) 대신 "열기"만 보인다.
			Action = UPDInteractionPromptWidget::Text(TEXT("Prompt.Open"));
		}
		else if (Door && UPDTutorialSubsystem::IsTutorialWorld(Door))
		{
			// 튜토리얼은 상태(잠김·열기·닫기) 없이 "문"만 보인다. 레이드 문은 아래처럼 상태를 보인다.
			Action = NSLOCTEXT("PADO.Door", "Name", "문");
		}
		else if (Door)
		{
			Name = NSLOCTEXT("PADO.Door", "Name", "문");
			Action = Door->IsOpen() ? NSLOCTEXT("PADO.Door", "Close", "닫기")
				: Door->IsLocked() ? NSLOCTEXT("PADO.Door", "Locked", "잠김")
				: UPDInteractionPromptWidget::Text(TEXT("Prompt.Open"));
		}
		else
		{
			// 시체 종류와 관계없이 "시체"로 통일한다(루팅 창 제목과 같다).
			Name = PDInventoryUI::GetText(TEXT("Container.CorpseTitle"));
			Action = UPDInteractionPromptWidget::Text(TEXT("Prompt.Search"));
		}
		return true;
	};
	// E로 선택된 대상이 우선이고, 설치 지점의 발견 범위는 표시 전용이다.
	bool bShow;
	AActor* PreviewCharge = nullptr;
	if (bReady && Gate)
	{
		bShow = ProjectAnchor(Target, Gate->GetConsolePromptLocation());
		Name = NSLOCTEXT("PADO.FieldExit", "Name", "필드 탈출구");
		Action = NSLOCTEXT("PADO.FieldExit", "Activate", "탈출구 가동");
	}
	else if (bReady && ChargePoint)
	{
		bShow = ProjectAnchor(Target, ChargePoint->GetActorLocation() + FVector(0, 0, 42));
		Name = ChargePoint->GetEntranceName();
		Action = NSLOCTEXT("PADO.CaveCharge", "Install", "TNT 설치");
	}
	else if (!bReady && View.Raid && APDCaveChargePoint::HasPendingQuest(Character->GetPlayerState())
		&& Interaction->FindInteractionPreviewTarget(CaveChargePreviewDistance,
			[&](AActor* Candidate, UPrimitiveComponent*)
			{
				const auto* Point = Cast<APDCaveChargePoint>(Candidate);
				return Point && !Point->IsInstalled() && !Point->GetTargetId().IsNone()
					&& ProjectAnchor(Candidate, Candidate->GetActorLocation() + FVector(0, 0, 42));
			}, PreviewCharge))
	{
		Target = PreviewCharge;
		bShow = true;
		if (Interaction->GetDistanceToTarget(Target) <= Interaction->GetInteractionReach()
			&& !APDCaveChargePoint::HasChargeItem(Character->GetPlayerState()))
		{
			Name = CastChecked<APDCaveChargePoint>(Target)->GetEntranceName();
			Action = NSLOCTEXT("PADO.CaveCharge", "ItemRequired", "TNT 필요 · 개인 보관함 확인");
		}
	}
	else
	{
		bShow = bReady ? ProjectLoot(Target, AimedComponent)
			: Interaction->FindInteractionPreviewTarget(LootPreviewDistance, ProjectLoot, Target);
		// 가동 전 탈출구는 콘솔에 닿기 전부터 같은 카드로 이름과 할 일을 보인다. E 키는 콘솔에 닿으면 위 분기에서 붙는다.
		AActor* PreviewGate = nullptr;
		if (!bShow && !bReady && Interaction->FindInteractionPreviewTarget(FieldExitPreviewDistance,
			[&](AActor* Candidate, UPrimitiveComponent*)
			{
				const auto* CandidateGate = Cast<APDFieldExitGate>(Candidate);
				return CandidateGate && CandidateGate->GetStatus().Phase == EPDFieldExitPhase::Idle
					&& ProjectAnchor(Candidate, CandidateGate->GetConsolePromptLocation());
			}, PreviewGate))
		{
			Target = PreviewGate;
			bShow = true;
			Name = NSLOCTEXT("PADO.FieldExit", "Name", "필드 탈출구");
			Action = NSLOCTEXT("PADO.FieldExit", "Activate", "탈출구 가동");
		}
	}
	if (!bShow)
	{
		HideLootPrompt();
		return;
	}
	LootPromptTarget = Target;
	LootPromptAnchorOffset = VisibleAnchor - Target->GetActorLocation();
	const bool bShowDetails = bReady || !Action.IsEmpty();
	LootPrompt->RefreshInteractionKey(bReady ? View.Player->GetLocalPlayer() : nullptr);
	if (!LootPrompt->IsVisible() || !LootPromptName.EqualTo(Name) || !LootPromptAction.EqualTo(Action)
		|| LootPrompt->IsPromptVisible() != bShowDetails)
	{
		LootPrompt->SetName(Name);
		LootPrompt->SetPrompt(Action, bShowDetails);
		LootPrompt->SetVisibility(ESlateVisibility::HitTestInvisible);
		LootPrompt->ForceLayoutPrepass();
		LootPromptName = MoveTemp(Name);
		LootPromptAction = MoveTemp(Action);
	}
	PositionLootPrompt(Position, View.Size);
}

void UPDRaidHUDWidget::PositionLootPrompt(FVector2D Position, const FVector2D& Size)
{
	constexpr float Margin = 8.f;
	const FVector2D Inset = (LootPrompt->GetDesiredSize() * .5 + FVector2D(Margin)).ComponentMin(Size * .5);
	Position.X = FMath::Clamp(Position.X, Inset.X, Size.X - Inset.X);
	Position.Y = FMath::Clamp(Position.Y, Inset.Y, Size.Y - Inset.Y);
	LootPrompt->FitLootDetailsToViewport(Position, Size, Margin);
	if (auto* PromptSlot = Cast<UCanvasPanelSlot>(LootPrompt->Slot); PromptSlot && !PromptSlot->GetPosition().Equals(Position))
		PromptSlot->SetPosition(Position);
}
