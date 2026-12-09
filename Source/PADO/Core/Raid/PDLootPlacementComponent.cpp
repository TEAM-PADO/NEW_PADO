#include "Core/Raid/PDLootPlacementComponent.h"

#include "Components/SceneComponent.h"
#include "Core/Raid/PDLootCratePoint.h"
#include "Core/Raid/PDLootFloorCheck.h"
#include "Components/StaticMeshComponent.h"
#include "Core/Raid/PDRaidGameState.h"
#include "Core/Raid/PDRaidLootZoneLayout.h"
#include "Engine/World.h"
#include "Engine/StaticMesh.h"
#include "EngineUtils.h"
#include "Inventory/Loot/PDLootBoxActor.h"
#include "Inventory/Loot/PDLootContainerComponent.h"
#include "Inventory/Loot/PDRaidLootDefinition.h"
#include "Item/Catalog/PDItemCatalogSubsystem.h"
#include "Kismet/GameplayStatics.h"
#include "PADO.h"

namespace PDLootPlacement
{
	/** @brief 태그에서 유일한 값을 읽고 누락·중복은 거절합니다. */
	bool ReadTag(const USceneComponent& Component, const FString& Prefix, FString& OutValue)
	{
		OutValue.Reset();
		bool bFound = false;
		for (const FName Tag : Component.ComponentTags)
		{
			const FString Value = Tag.ToString();
			if (Value.StartsWith(Prefix, ESearchCase::CaseSensitive))
			{
				if (bFound) { return false; }
				bFound = true;
				OutValue = Value.Mid(Prefix.Len());
			}
		}
		return bFound && !OutValue.IsEmpty();
	}

	/** @brief 선택 순서가 컴포넌트 열거 순서에 의존하지 않도록 셔플합니다. */
	template <typename T>
	void Shuffle(TArray<T>& Values, FRandomStream& Random)
	{
		for (int32 Index = Values.Num() - 1; Index > 0; --Index)
		{
			Values.Swap(Index, Random.RandRange(0, Index));
		}
	}

	/** @brief 후보 위아래에서 바닥을 찾는 범위와 바닥 위 여유입니다. */
	constexpr double FloorSearchUp = 30.0;
	constexpr double FloorSearchDown = 30.0;
	constexpr double FloorClearance = 0.5;

	/**
	 * @brief 후보는 바닥 기준이므로 메시의 회전된 하단을 후보 높이에 맞춥니다.
	 * 지형·바닥이 후보와 몇 cm 어긋나도 뜨거나 묻히지 않도록 상자 모양으로 아래를 훑어 실제 바닥에 내려놓습니다.
	 * 위쪽 시작점이 이미 막혔거나 범위 안에 바닥이 없으면 후보 높이를 그대로 씁니다.
	 */
	FVector GetFloorAdjustedLocation(const UWorld* World, const USceneComponent& Candidate, const UClass& BoxClass,
		const FVector& SpawnScale = FVector::OneVector)
	{
		FVector Location = Candidate.GetComponentLocation();
		const APDLootBoxActor* DefaultBox = BoxClass.GetDefaultObject<APDLootBoxActor>();
		const UStaticMeshComponent* Mesh = DefaultBox ? Cast<UStaticMeshComponent>(DefaultBox->GetRootComponent()) : nullptr;
		if (!Mesh || !Mesh->GetStaticMesh()) { return Location; }
		const FQuat Rotation = Candidate.GetComponentQuat();
		// 스폰은 루트의 CDO 상대 변환(스케일 2 금고·케이스 등)에 지점 스케일까지 곱하므로 바닥 계산도 같은 크기로 합니다.
		const FBox LocalBounds = Mesh->GetStaticMesh()->GetBoundingBox().TransformBy(Mesh->GetRelativeTransform())
			.TransformBy(FTransform(FQuat::Identity, FVector::ZeroVector, SpawnScale));
		const FBox RotatedBounds = LocalBounds.TransformBy(FTransform(Rotation, FVector::ZeroVector, FVector::OneVector));
		Location.Z -= RotatedBounds.Min.Z;
		if (!World || !LocalBounds.IsValid) { return Location; }

		const FVector Center = Location + Rotation.RotateVector(LocalBounds.GetCenter());
		FCollisionQueryParams Query(SCENE_QUERY_STAT(PDLootFloorSnap), false);
		FHitResult Hit;
		// 벽에 붙인 상자가 시작부터 벽에 걸려 바닥 찾기를 건너뛰지 않도록 수평으로 1cm 줄여 훑습니다.
		const FVector Extent = LocalBounds.GetExtent();
		const FVector SweepExtent(FMath::Max(1.0, Extent.X - 1.0), FMath::Max(1.0, Extent.Y - 1.0), Extent.Z);
		const bool bHit = World->SweepSingleByChannel(Hit, Center + FVector(0.0, 0.0, FloorSearchUp),
			Center - FVector(0.0, 0.0, FloorSearchDown), Rotation, Mesh->GetCollisionObjectType(),
			FCollisionShape::MakeBox(SweepExtent), Query,
			FCollisionResponseParams(Mesh->GetCollisionResponseToChannels()));
		if (bHit && !Hit.bStartPenetrating)
		{
			Location.Z += Hit.Location.Z - Center.Z + FloorClearance;
		}
		return Location;
	}

	/**
	 * @brief 생성된 상자(BP 컴포넌트까지 등록된 실제 액터)가 벽·잔해에 걸렸는지 보고, 걸렸으면 수평으로 조금씩 비켜 빈자리로 옮깁니다.
	 * CDO로 미리 검사하면 컴포넌트가 등록되지 않아 통과해 버리므로 생성 후의 실제 액터로 검사합니다. 끝까지 막히면 false입니다.
	 */
	bool MoveToFreeSpot(UWorld* World, AActor& Box, double& OutNudgeCm)
	{
		OutNudgeCm = 0.0;
		if (!World) { return true; }
		const FVector Base = Box.GetActorLocation();
		const FRotator Rotation = Box.GetActorRotation();
		if (!World->EncroachingBlockingGeometry(&Box, Base, Rotation)) { return true; }
		static constexpr double Distances[] = {3.0, 6.0, 10.0, 15.0, 22.0};
		for (const double Distance : Distances)
		{
			for (int32 Step = 0; Step < 8; ++Step)
			{
				const double Angle = Step * UE_DOUBLE_PI / 4.0;
				const FVector Candidate = Base + FVector(FMath::Cos(Angle) * Distance, FMath::Sin(Angle) * Distance, 1.0);
				if (!World->EncroachingBlockingGeometry(&Box, Candidate, Rotation))
				{
					Box.SetActorLocation(Candidate);
					OutNudgeCm = Distance;
					return true;
				}
			}
		}
		return false;
	}
}

UPDLootPlacementComponent::UPDLootPlacementComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
}

bool FPDLootBuildingRule::TryGetCountRange(const int32 StartingPlayerCount, FPDLootCountRange& OutRange) const
{
	OutRange = FPDLootCountRange();
	if (StartingPlayerCount < 1 || StartingPlayerCount > 4 || PlayerCountRanges.Num() != 4) { return false; }
	for (const FPDLootCountRange& Range : PlayerCountRanges)
	{
		if (Range.MinBoxCount < 1 || Range.MaxBoxCount < Range.MinBoxCount) { return false; }
	}
	OutRange = PlayerCountRanges[StartingPlayerCount - 1];
	return true;
}

void UPDLootPlacementComponent::BeginPlay()
{
	Super::BeginPlay();
	if (!GetOwner() || !GetOwner()->HasAuthority() || !GetWorld()) { return; }
	APDRaidGameState* State = GetWorld()->GetGameState<APDRaidGameState>();
	if (!State)
	{
		UE_LOG(LogPDSession, Warning, TEXT("상자 배치: 레이드 GameState가 없어 시작 알림을 연결하지 못했습니다."));
		return;
	}
	BoundState = State;
	StartedHandle = State->OnRaidStarted().AddUObject(this, &ThisClass::HandleRaidStarted);
	FGuid RaidId;
	int32 StartingCount = 0;
	if (State->TryGetRaidStartInfo(RaidId, StartingCount) && State->IsMatchInProgress() && !State->IsRaidClosing())
	{
		HandleRaidStarted(RaidId, StartingCount);
	}
}

void UPDLootPlacementComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (APDRaidGameState* State = BoundState.Get()) { State->OnRaidStarted().Remove(StartedHandle); }
	BoundState.Reset();
	StartedHandle.Reset();
	Super::EndPlay(EndPlayReason);
}

void UPDLootPlacementComponent::HandleRaidStarted(const FGuid& RaidId, const int32 StartingPlayerCount)
{
	UWorld* World = GetWorld();
	if (!GetOwner() || !GetOwner()->HasAuthority() || !World || World->bIsTearingDown
		|| !RaidId.IsValid() || StartingPlayerCount < 1 || StartingPlayerCount > 4 || ProcessedRaidId == RaidId)
	{
		return;
	}
	/** 중복 알림 또는 재진입은 이미 생성한 상자를 다시 만들지 않습니다. */
	ProcessedRaidId = RaidId;
	const UPDLootPlacementSettings* Settings = GetDefault<UPDLootPlacementSettings>();
	if (!Settings) { return; }
	const FString MapPackage = UWorld::RemovePIEPrefix(World->GetOutermost()->GetName());
	UPDRaidLootDefinition* Budget = nullptr;
	const UPDItemCatalog* Catalog = nullptr;
	for (const FPDLootMapRule& MapRule : Settings->MapLoot)
	{
		if (MapRule.Map.ToSoftObjectPath().GetLongPackageName() != MapPackage) continue;
		if (Budget)
		{
			UE_LOG(LogPDSession, Error, TEXT("상자 내용물: 맵 설정 중복: %s"), *MapPackage);
			return;
		}
		Budget = MapRule.LootDefinition.LoadSynchronous();
		Catalog = UPDItemCatalogSubsystem::GetCatalog(this);
		FString Error;
		if (!Budget || !Catalog || !Budget->ValidateBudget(Catalog, Error))
		{
			UE_LOG(LogPDSession, Error, TEXT("상자 내용물: 맵 총량 설정 오류: %s / %s"), *MapPackage, *Error);
			return;
		}
	}
	const APDRaidLootZoneLayout* ZoneLayout = nullptr;
	if (Budget)
	{
		TActorIterator<APDRaidLootZoneLayout> Layouts(World);
		if (Layouts)
		{
			ZoneLayout = *Layouts;
			++Layouts;
		}
		if (!ZoneLayout || Layouts || !ZoneLayout->IsValidFor(*Budget))
		{
			UE_LOG(LogPDSession, Error, TEXT("상자 내용물: 맵에 유효한 구역 설정이 하나 필요합니다: %s"), *MapPackage);
			return;
		}
	}
	TMap<FName, TArray<UPDLootContainerComponent*>> ZoneContainers;

	TSet<UClass*> SeenClasses;
	int32 TotalSpawned = 0;
	int32 TotalRequested = 0;
	int32 BuildingCount = 0;
	for (const FPDLootBuildingRule& Rule : Settings->BuildingRules)
	{
		if (Rule.BuildingClass.IsNull()) { continue; }
		UClass* BuildingClass = Rule.BuildingClass.LoadSynchronous();
		FPDLootCountRange CountRange;
		if (!BuildingClass || SeenClasses.Contains(BuildingClass) || !Rule.TryGetCountRange(StartingPlayerCount, CountRange))
		{
			UE_LOG(LogPDSession, Error, TEXT("상자 배치: 건물 설정 오류 또는 중복: %s"), *Rule.BuildingClass.ToString());
			continue;
		}
		SeenClasses.Add(BuildingClass);
		UClass* BoxClass = Rule.BoxClass.LoadSynchronous();
		if (!BoxClass)
		{
			UE_LOG(LogPDSession, Warning, TEXT("상자 배치: 상자 클래스 미설정: %s"), *Rule.BuildingClass.ToString());
			continue;
		}

		for (TActorIterator<AActor> It(World, BuildingClass); It; ++It)
		{
			AActor* Building = *It;
			if (!IsValid(Building)) { continue; }
			const FName LootZone = ZoneLayout
				? ZoneLayout->ResolveZone(Building->GetActorLocation(), ZoneLayout->GetActorLocation()) : NAME_None;
			TMap<FString, TArray<USceneComponent*>> Areas;
			TSet<FString> CandidateIds;
			TInlineComponentArray<USceneComponent*> Components(Building);
			for (USceneComponent* Component : Components)
			{
				if (!IsValid(Component) || !Component->ComponentHasTag(TEXT("LootCandidate"))) { continue; }
				FString Area, Id, Schema, MaxPerArea;
				if (!PDLootPlacement::ReadTag(*Component, TEXT("LootCandidate.Area="), Area)
					|| !PDLootPlacement::ReadTag(*Component, TEXT("LootCandidate.Id="), Id)
					|| !PDLootPlacement::ReadTag(*Component, TEXT("LootCandidate.Schema="), Schema) || Schema != TEXT("1")
					|| !PDLootPlacement::ReadTag(*Component, TEXT("LootCandidate.MaxPerArea="), MaxPerArea) || MaxPerArea != TEXT("1")
					|| CandidateIds.Contains(Id))
				{
					UE_LOG(LogPDSession, Warning, TEXT("상자 배치: 후보 태그 오류: %s / %s"), *GetNameSafe(Building), *GetNameSafe(Component));
					continue;
				}
				CandidateIds.Add(Id);
				Areas.FindOrAdd(Area).Add(Component);
			}

			TArray<FString> AreaNames;
			Areas.GetKeys(AreaNames);
			AreaNames.Sort();
			/** 건물 객체 경로는 현재 월드에서만 사용하는 식별자이며 영구 ID가 아닙니다. */
			FRandomStream Random(HashCombine(GetTypeHash(RaidId), GetTypeHash(Building->GetPathName())));
			/** 개수는 해당 건물에서 한 번만 추첨하며 이후 참가자 변화로 갱신하지 않습니다. */
			const int32 RequestedCount = Random.RandRange(CountRange.MinBoxCount, CountRange.MaxBoxCount);
			++BuildingCount;
			TotalRequested += RequestedCount;
			PDLootPlacement::Shuffle(AreaNames, Random);
			int32 Spawned = 0;
			for (const FString& Area : AreaNames)
			{
				if (Spawned >= RequestedCount) { break; }
				TArray<USceneComponent*>& Candidates = Areas.FindChecked(Area);
				Candidates.Sort([](const USceneComponent& A, const USceneComponent& B) { return A.GetName() < B.GetName(); });
				PDLootPlacement::Shuffle(Candidates, Random);
				for (const USceneComponent* Candidate : Candidates)
				{
					const FTransform Transform(Candidate->GetComponentQuat(), PDLootPlacement::GetFloorAdjustedLocation(World, *Candidate, *BoxClass), FVector::OneVector);
					APDLootBoxActor* Box = World->SpawnActorDeferred<APDLootBoxActor>(BoxClass, Transform, nullptr, nullptr,
						ESpawnActorCollisionHandlingMethod::DontSpawnIfColliding);
					if (!Box) { continue; }
					UPDLootContainerComponent* Container = Box->GetLootContainer();
					if (!Container) { Box->Destroy(); continue; }
					/** 맵 총량과 상자 자체의 테이블을 이중 지급하지 않습니다. */
					if (Budget)
					{
						Container->SetRollLootAtBeginPlay(false);
						Container->SetLootTable(nullptr);
					}
					UGameplayStatics::FinishSpawningActor(Box, Transform);
					if (!IsValid(Box)) { continue; }
					// 잔해 위·한쪽 뜬 자리면 근처 평평한 바닥으로 비키고, 없으면 이 후보를 버리고 다음 후보를 씁니다.
					if (const PDLootFloor::EResult Floor = PDLootFloor::CheckActorFloor(World, *Box); !PDLootFloor::IsAcceptable(Floor))
					{
						double MovedCm = 0.0;
						if (!PDLootFloor::MoveToFlatSpot(World, *Box, MovedCm))
						{
							UE_LOG(LogPDSession, Warning, TEXT("상자 후보 생성 실패(바닥 %s): %s / %s"),
								PDLootFloor::ToString(Floor), *GetNameSafe(Building), *GetNameSafe(Candidate));
							Box->Destroy();
							continue;
						}
						UE_LOG(LogPDSession, Log, TEXT("상자 후보 바닥 보정(%s): %s / %s / %.0fcm"),
							PDLootFloor::ToString(Floor), *GetNameSafe(Building), *GetNameSafe(Candidate), MovedCm);
					}
					if (Budget)
					{
						Box->Tags.Add(FName(*FString::Printf(TEXT("LootZone=%s"), *LootZone.ToString())));
						ZoneContainers.FindOrAdd(LootZone).Add(Container);
					}
					++Spawned;
					++TotalSpawned;
					break;
				}
			}
			UE_LOG(LogPDSession, Display, TEXT("상자 건물 배치: Raid=%s 건물=%s 범위=%d~%d 추첨=%d 생성=%d"),
				*RaidId.ToString(), *Building->GetPathName(), CountRange.MinBoxCount, CountRange.MaxBoxCount, RequestedCount, Spawned);
			if (Spawned < CountRange.MinBoxCount)
			{
				UE_LOG(LogPDSession, Error, TEXT("상자 배치: 최소 %d개를 충족하지 못했습니다: %s"), CountRange.MinBoxCount, *Building->GetPathName());
			}
			else if (Spawned < RequestedCount)
			{
				UE_LOG(LogPDSession, Warning, TEXT("상자 배치: 요청 %d개 중 %d개 생성: %s"), RequestedCount, Spawned, *Building->GetPathName());
			}
		}
	}
	/** Level-placed crate points: base, party-size and luck points share the zone budget with building crates. */
	int32 PointCount = 0;
	int32 PointSpawned = 0;
	int32 PointNudged = 0;
	int32 PointBlocked = 0;
	int32 PointLeveled = 0;
	int32 PointBadFloor = 0;
	struct FEligiblePoint { APDLootCratePoint* Point; UClass* BoxClass; FName Zone; };
	TArray<FEligiblePoint> Eligible;
	TMap<FName, TArray<FEligiblePoint>> Backups;
	for (TActorIterator<APDLootCratePoint> It(World); It; ++It)
	{
		APDLootCratePoint* Point = *It;
		if (!IsValid(Point)) continue;
		++PointCount;
		if (!Point->ShouldSpawn(RaidId, StartingPlayerCount)) continue;
		UClass* BoxClass = Point->BoxClass.LoadSynchronous();
		if (!BoxClass || !Point->GetPlacementComponent())
		{
			UE_LOG(LogPDSession, Warning, TEXT("상자 지점: 상자 클래스 미설정: %s"), *Point->GetPathName());
			continue;
		}
		const FName LootZone = !Point->ZoneOverride.IsNone() ? Point->ZoneOverride
			: ZoneLayout ? ZoneLayout->ResolveZone(Point->GetActorLocation(), ZoneLayout->GetActorLocation()) : NAME_None;
		Eligible.Add({Point, BoxClass, LootZone});
	}
	/** 구역에 상자 수 상한이 있으면 후보 중에서 그 수만큼만 판마다 다시 뽑습니다. 순서는 경로 이름으로 고정해 같은 판이면 같은 결과가 나옵니다. */
	if (Budget)
	{
		Eligible.Sort([](const FEligiblePoint& A, const FEligiblePoint& B) { return A.Point->GetPathName() < B.Point->GetPathName(); });
		TSet<const APDLootCratePoint*> Dropped;
		for (const FPDRaidLootZone& Zone : Budget->Zones)
		{
			const int32 Cap = Zone.GetBoxCount(StartingPlayerCount);
			if (Cap <= 0) continue;
			TArray<FVector> Locations;
			TArray<bool> Guaranteed;
			TArray<const APDLootCratePoint*> ZonePoints;
			TArray<FEligiblePoint> ZoneEntries;
			for (const FEligiblePoint& Entry : Eligible)
			{
				if (Entry.Zone != Zone.ZoneId) continue;
				ZonePoints.Add(Entry.Point);
				ZoneEntries.Add(Entry);
				Locations.Add(Entry.Point->GetActorLocation());
				Guaranteed.Add(Entry.Point->bGuaranteed);
			}
			if (ZonePoints.Num() <= Cap) continue;
			FRandomStream Random(HashCombine(GetTypeHash(RaidId), GetTypeHash(FName(*(Zone.ZoneId.ToString() + TEXT(".Points"))))));
			TArray<int32> Picked;
			UPDRaidLootDefinition::SelectBoxPoints(Locations, Guaranteed, Cap, Budget->PointMinSpacingMeters * 100.0, Random, Picked);
			TSet<int32> Keep(Picked);
			TArray<FEligiblePoint>& ZoneBackups = Backups.FindOrAdd(Zone.ZoneId);
			for (int32 I = 0; I < ZonePoints.Num(); ++I)
			{
				if (Keep.Contains(I)) continue;
				Dropped.Add(ZonePoints[I]);
				ZoneBackups.Add(ZoneEntries[I]);
			}
			// 뽑힌 자리가 막히면 이 순서대로 대신 씁니다.
			PDLootPlacement::Shuffle(ZoneBackups, Random);
			UE_LOG(LogPDSession, Display, TEXT("상자 지점 추첨: Zone=%s 후보=%d 상한=%d"), *Zone.ZoneId.ToString(), ZonePoints.Num(), Cap);
		}
		Eligible.RemoveAll([&Dropped](const FEligiblePoint& Entry) { return Dropped.Contains(Entry.Point); });
	}
	for (int32 EntryIndex = 0; EntryIndex < Eligible.Num(); ++EntryIndex)
	{
		const FEligiblePoint Entry = Eligible[EntryIndex];
		APDLootCratePoint* Point = Entry.Point;
		UClass* BoxClass = Entry.BoxClass;
		USceneComponent* Placement = Point->GetPlacementComponent();
		const FName LootZone = Entry.Zone;
		// 레벨에서 지점 액터를 키우면 생성되는 상자도 같은 배율로 커집니다(에디터 미리보기와 같은 크기).
		const FVector SpawnScale = Placement->GetComponentScale().GetAbs();
		const FTransform Transform(Placement->GetComponentQuat(), PDLootPlacement::GetFloorAdjustedLocation(World, *Placement, *BoxClass, SpawnScale), SpawnScale);
		// 겹침 판정은 생성 뒤 실제 액터로 하므로 여기서는 항상 생성합니다(MoveToFreeSpot).
		APDLootBoxActor* Box = World->SpawnActorDeferred<APDLootBoxActor>(BoxClass, Transform, nullptr, nullptr,
			ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
		if (!Box) continue;
		UPDLootContainerComponent* Container = Box->GetLootContainer();
		if (!Container) { Box->Destroy(); continue; }
		if (Budget)
		{
			Container->SetRollLootAtBeginPlay(false);
			Container->SetLootTable(nullptr);
		}
		UGameplayStatics::FinishSpawningActor(Box, Transform);
		if (!IsValid(Box)) continue;
		double NudgeCm = 0.0;
		if (!PDLootPlacement::MoveToFreeSpot(World, *Box, NudgeCm))
		{
			// 벽·잔해에 걸려 비켜도 빈자리가 없으면 빼고, 같은 구역의 남은 후보로 대신 채웁니다.
			UE_LOG(LogPDSession, Warning, TEXT("상자 지점 생성 실패(겹침): %s / %s / Zone=%s"),
				*Point->GetActorNameOrLabel(), *BoxClass->GetName(), *LootZone.ToString());
			++PointBlocked;
			Box->Destroy();
			if (TArray<FEligiblePoint>* ZoneBackups = Backups.Find(LootZone); ZoneBackups && !ZoneBackups->IsEmpty())
			{
				Eligible.Add(ZoneBackups->Pop(EAllowShrinking::No));
			}
			continue;
		}
		// 잔해 위·한쪽 뜬 자리면 근처(최대 약 60cm) 평평한 바닥으로 옮기고, 없으면 겹침과 같이 빼고 같은 구역 예비 후보로 채웁니다.
		if (const PDLootFloor::EResult Floor = PDLootFloor::CheckActorFloor(World, *Box); !PDLootFloor::IsAcceptable(Floor))
		{
			double MovedCm = 0.0;
			if (!PDLootFloor::MoveToFlatSpot(World, *Box, MovedCm))
			{
				UE_LOG(LogPDSession, Warning, TEXT("상자 지점 생성 실패(바닥 %s): %s / %s / Zone=%s"),
					PDLootFloor::ToString(Floor), *Point->GetActorNameOrLabel(), *BoxClass->GetName(), *LootZone.ToString());
				++PointBadFloor;
				Box->Destroy();
				if (TArray<FEligiblePoint>* ZoneBackups = Backups.Find(LootZone); ZoneBackups && !ZoneBackups->IsEmpty())
				{
					Eligible.Add(ZoneBackups->Pop(EAllowShrinking::No));
				}
				continue;
			}
			++PointLeveled;
			UE_LOG(LogPDSession, Log, TEXT("상자 지점 바닥 보정(%s): %s / %s / %.0fcm"),
				PDLootFloor::ToString(Floor), *Point->GetActorNameOrLabel(), *BoxClass->GetName(), MovedCm);
		}
		if (NudgeCm > 0.0)
		{
			++PointNudged;
			UE_LOG(LogPDSession, Log, TEXT("상자 지점 겹침 회피: %s / %s / %.0fcm"), *Point->GetActorNameOrLabel(), *BoxClass->GetName(), NudgeCm);
		}
		if (Budget)
		{
			Box->Tags.Add(FName(*FString::Printf(TEXT("LootZone=%s"), *LootZone.ToString())));
			ZoneContainers.FindOrAdd(LootZone).Add(Container);
		}
		++PointSpawned;
		++TotalSpawned;
	}
	if (PointCount > 0)
	{
		UE_LOG(LogPDSession, Display, TEXT("상자 지점 배치: Raid=%s 시작인원=%d 지점=%d 생성=%d 비켜놓음=%d 막힘=%d 바닥보정=%d 바닥불량=%d"), *RaidId.ToString(), StartingPlayerCount, PointCount, PointSpawned, PointNudged, PointBlocked, PointLeveled, PointBadFloor);
	}
	if (Budget)
	{
		for (const FPDRaidLootZone& Zone : Budget->Zones)
		{
			const TArray<UPDLootContainerComponent*>* Containers = ZoneContainers.Find(Zone.ZoneId);
			TArray<FPDItemContainer> Plans;
			TArray<FName> Kinds;
			if (Containers) for (const auto* Container : *Containers)
			{
				Plans.Add(Container->GetContainer());
				const APDLootBoxActor* Box = Cast<APDLootBoxActor>(Container->GetOwner());
				Kinds.Add(Box ? Box->LootKind : NAME_None);
			}
			FRandomStream Random(HashCombine(GetTypeHash(RaidId), GetTypeHash(Zone.ZoneId)));
			FString Error;
			if (!Budget->PopulateZone(Zone.ZoneId, StartingPlayerCount, *Catalog, Random, Plans, Error, Kinds))
			{
				UE_LOG(LogPDSession, Error, TEXT("상자 내용물 배분 실패: %s"), *Error);
				if (Containers) for (auto* Container : *Containers)
				{
					Container->GetOwner()->Destroy();
					--TotalSpawned;
				}
				continue;
			}
			int32 Quantity = 0;
			int32 Filled = 0;
			for (int32 I = 0; I < Plans.Num(); ++I)
			{
				if (Plans[I].IsEmpty())
				{
					// There may be more candidate shells than indivisible loot bundles.
					(*Containers)[I]->GetOwner()->Destroy();
					--TotalSpawned;
					continue;
				}
				for (const FPDItemContainerEntry& Entry : Plans[I].GetEntries()) Quantity += Entry.Item.Quantity;
				(*Containers)[I]->ServerCommitContainer(MoveTemp(Plans[I]));
				++Filled;
			}
			UE_LOG(LogPDSession, Display, TEXT("상자 구역 총량: Raid=%s Zone=%s 시작인원=%d 상자=%d 물품수량=%d"),
				*RaidId.ToString(), *Zone.ZoneId.ToString(), StartingPlayerCount, Filled, Quantity);
		}
	}
	UE_LOG(LogPDSession, Display, TEXT("상자 배치: Raid=%s 시작인원=%d 건물=%d 추첨합계=%d 생성=%d. 맵 총량=%s"),
		*RaidId.ToString(), StartingPlayerCount, BuildingCount, TotalRequested, TotalSpawned, *GetNameSafe(Budget));
}
