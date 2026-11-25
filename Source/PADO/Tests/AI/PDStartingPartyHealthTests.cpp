#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "AbilitySystemComponent.h"
#include "AbilitySystem/Attribute/PDHealthAttributeSet.h"
#include "AI/Raider/PDRaiderStatsComponent.h"
#include "AI/Raider/PDRaiderStatsData.h"
#include "AI/RangedEnemy/PDRangedEnemy.h"
#include "AI/Zombie/Elite/PDZombieElite.h"
#include "Core/Raid/PDRaidGameState.h"
#include "Tests/PDTestWorldUtils.h"
#include "UObject/UnrealType.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDStartingPartyHealthTest, "PADO.AI.StartingPartyHealth",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDStartingPartyHealthTest::RunTest(const FString& Parameters)
{
	const float ExpectedMultipliers[] = {1.0f, 1.7f, 2.4f, 3.1f};
	for (int32 Players = 1; Players <= UE_ARRAY_COUNT(ExpectedMultipliers); ++Players)
	{
		FWorldContext* Context = nullptr;
		UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(Context);
		if (!TestNotNull(TEXT("World"), World)) return false;
		ON_SCOPE_EXIT { PDTestWorldUtils::DestroyTestWorld(World); };
		APDRaidGameState* Raid = World->SpawnActor<APDRaidGameState>();
		if (!TestNotNull(TEXT("Raid"), Raid)) return false;
		World->SetGameState(Raid);

		APDRangedEnemy* Boss = World->SpawnActor<APDRangedEnemy>(FVector(600.0, 0.0, 150.0), FRotator::ZeroRotator);
		APDZombieElite* Elite = World->SpawnActor<APDZombieElite>(FVector(0.0, 0.0, 150.0), FRotator::ZeroRotator);
		if (!TestNotNull(TEXT("Raider"), Boss) || !TestNotNull(TEXT("Elite"), Elite)) return false;
		UPDRaiderStatsComponent* StatsComponent = NewObject<UPDRaiderStatsComponent>(Boss);
		UPDRaiderBossStatsData* Stats = NewObject<UPDRaiderBossStatsData>(StatsComponent);
		Stats->MaxHealth = 400.0f;
		FObjectProperty* StatsProperty = FindFProperty<FObjectProperty>(StatsComponent->GetClass(), TEXT("Stats"));
		if (!TestNotNull(TEXT("Raider stats slot"), StatsProperty)) return false;
		StatsProperty->SetObjectPropertyValue_InContainer(StatsComponent, Stats);
		Boss->AddInstanceComponent(StatsComponent);
		StatsComponent->RegisterComponent();
		Boss->DispatchBeginPlay();
		Elite->DispatchBeginPlay();

		const FGameplayAttribute MaxHealth = UPDHealthAttributeSet::GetMaxHealthAttribute();
		const FGameplayAttribute Health = UPDHealthAttributeSet::GetHealthAttribute();
		UAbilitySystemComponent* BossASC = Boss->GetAbilitySystemComponent();
		UAbilitySystemComponent* EliteASC = Elite->GetAbilitySystemComponent();
		const float EliteSoloHealth = Elite->GetStats().MaxHealth;
		TestEqual(TEXT("Raider before confirmation"), BossASC->GetNumericAttribute(MaxHealth), 400.0f);
		TestEqual(TEXT("Elite before confirmation"), EliteASC->GetNumericAttribute(MaxHealth), EliteSoloHealth);
		EliteASC->SetNumericAttributeBase(Health, EliteSoloHealth * 0.5f);

		// Simulate the authoritative notification. The raid tests cover how the roster is confirmed.
		Raid->OnRaidStarted().Broadcast(FGuid::NewGuid(), Players);
		const float ExpectedMultiplier = ExpectedMultipliers[Players - 1];
		TestEqual(TEXT("Raider scaled max health"), BossASC->GetNumericAttribute(MaxHealth), 400.0f * ExpectedMultiplier, 0.01f);
		TestEqual(TEXT("Raider scaled current health"), BossASC->GetNumericAttribute(Health), 400.0f * ExpectedMultiplier, 0.01f);
		TestEqual(TEXT("Elite scaled max health"), EliteASC->GetNumericAttribute(MaxHealth), EliteSoloHealth * ExpectedMultiplier, 0.01f);
		TestEqual(TEXT("Elite retains damage at confirmation"), EliteASC->GetNumericAttribute(Health), EliteSoloHealth * ExpectedMultiplier * 0.5f, 0.01f);
	}
	return true;
}

#endif
