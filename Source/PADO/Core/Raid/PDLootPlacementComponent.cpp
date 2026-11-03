#include "Core/Raid/PDLootPlacementComponent.h"

#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Core/Raid/PDRaidGameState.h"
#include "Engine/World.h"
#include "Engine/StaticMesh.h"
#include "EngineUtils.h"
#include "Inventory/Loot/PDLootBoxActor.h"
#include "Inventory/Loot/PDLootContainerComponent.h"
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

	/** @brief 후보는 바닥 기준이므로 메시의 회전된 하단을 후보 높이에 맞춥니다. */
	FVector GetFloorAdjustedLocation(const USceneComponent& Candidate, const UClass& BoxClass)
	{
		FVector Location = Candidate.GetComponentLocation();
		const APDLootBoxActor* DefaultBox = BoxClass.GetDefaultObject<APDLootBoxActor>();
		const UStaticMeshComponent* Mesh = DefaultBox ? Cast<UStaticMeshComponent>(DefaultBox->GetRootComponent()) : nullptr;
		if (Mesh && Mesh->GetStaticMesh())
		{
			const FBox LocalBounds = Mesh->GetStaticMesh()->GetBoundingBox();
			const FTransform RotationOnly(Candidate.GetComponentQuat(), FVector::ZeroVector, FVector::OneVector);
			const FBox RotatedBounds = LocalBounds.TransformBy(RotationOnly);
			Location.Z -= RotatedBounds.Min.Z;
		}
		return Location;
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
					const FTransform Transform(Candidate->GetComponentQuat(), PDLootPlacement::GetFloorAdjustedLocation(*Candidate, *BoxClass), FVector::OneVector);
					APDLootBoxActor* Box = World->SpawnActorDeferred<APDLootBoxActor>(BoxClass, Transform, nullptr, nullptr,
						ESpawnActorCollisionHandlingMethod::DontSpawnIfColliding);
					if (!Box) { continue; }
					UPDLootContainerComponent* Container = Box->GetLootContainer();
					if (!Container) { Box->Destroy(); continue; }
					/** 총량 배분 전 시험 단계에서는 BeginPlay 자동 추첨을 반드시 끕니다. */
					Container->SetRollLootAtBeginPlay(false);
					UGameplayStatics::FinishSpawningActor(Box, Transform);
					if (!IsValid(Box)) { continue; }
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
	UE_LOG(LogPDSession, Display, TEXT("상자 배치: Raid=%s 시작인원=%d 건물=%d 추첨합계=%d 생성=%d. 내용물 총량 배분은 미연결."),
		*RaidId.ToString(), StartingPlayerCount, BuildingCount, TotalRequested, TotalSpawned);
}
