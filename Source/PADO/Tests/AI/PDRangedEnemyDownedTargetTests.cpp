#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Tests/PDTestWorldUtils.h"
#include "Tests/PDCharacterTestUtils.h"
#include "AI/Components/PDAITargetSensingComponent.h"
#include "AI/RangedEnemy/PDRangedEnemy.h"
#include "AI/RangedEnemy/PDRangedEnemyController.h"
#include "AbilitySystemComponent.h"
#include "AbilitySystem/Effect/PDGE_Damage.h"
#include "AbilitySystem/Tag/PDAbilityGameplayTags.h"
#include "Character/PDHealthComponent.h"
#include "GameFramework/PlayerController.h"
#include "Perception/AIPerceptionComponent.h"
#include "Perception/AISenseConfig_Sight.h"
#include "TPSCharacterBase.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDRangedEnemyDownedTargetTest, "PADO.AI.RangedEnemy.DownedTarget",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

namespace PDRangedEnemyDownedTargetTests
{
	ATPSCharacterBase* SpawnPossessedPlayer(UWorld& World, const FActorSpawnParameters& Spawn, const FVector& Location)
	{
		ATPSCharacterBase* Player = PDCharacterTestUtils::SpawnPlayerCharacter(&World, Location);
		APlayerController* Controller = World.SpawnActor<APlayerController>(Spawn);
		if (!Player || !Controller) return nullptr;
		Controller->Possess(Player);
		return Player;
	}

	/** 빈사를 켠 뒤 치명 피해로 기절시킨다. */
	void Down(ATPSCharacterBase& Player)
	{
		UPDHealthComponent* Health = Player.GetHealthComponent();
		FindFProperty<FBoolProperty>(UPDHealthComponent::StaticClass(), TEXT("bCanBeDowned"))->SetPropertyValue_InContainer(Health, true);
		FindFProperty<FFloatProperty>(UPDHealthComponent::StaticClass(), TEXT("MaxDownedHealth"))->SetPropertyValue_InContainer(Health, 60.0f);
		UAbilitySystemComponent* AbilitySystem = Player.GetAbilitySystemComponent();
		const FGameplayEffectSpecHandle Spec = AbilitySystem->MakeOutgoingSpec(UPDGE_Damage::StaticClass(), 1.0f, AbilitySystem->MakeEffectContext());
		Spec.Data->SetSetByCallerMagnitude(TAG_PD_Data_Damage, 1000.0f);
		AbilitySystem->ApplyGameplayEffectSpecToSelf(*Spec.Data.Get());
	}
}

/**
 * 기절한 플레이어는 시야 안에 있어도 원거리 적의 공격 표적이 되지 않는다.
 * 실제 수집 경로(UPDAITargetSensingComponent::CollectVisibleTargets)의 시야 반경·시야각·Visibility 선 검사를 쓴다.
 * 한계: 지각 시스템의 Sight 쿼리는 시험 월드에서 돌지 않는다. 시야 설정은 BP 대신 시험에서 넣는다.
 * 엄폐 대기·사격 위치 이동 중 가려진 표적 유지 분기(기절 시 유지하지 않음)는 엄폐 상태를 만들 수 없어 확인하지 못한다.
 */
bool FPDRangedEnemyDownedTargetTest::RunTest(const FString& Parameters)
{
	using namespace PDRangedEnemyDownedTargetTests;
	FWorldContext* Context = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(Context);
	if (!TestNotNull(TEXT("Downed target world"), World)) return false;
	// 지각 컴포넌트가 시야 설정을 등록하려면 AI 지각 시스템이 있어야 한다. 컨트롤러 생성 전에 만든다.
	World->CreateAISystem();
	FActorSpawnParameters Spawn;
	Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	APDRangedEnemy* Enemy = World->SpawnActor<APDRangedEnemy>(FVector(0, 0, 100), FRotator::ZeroRotator, Spawn);
	APDRangedEnemyController* AI = World->SpawnActor<APDRangedEnemyController>(Spawn);
	ATPSCharacterBase* DownedPlayer = SpawnPossessedPlayer(*World, Spawn, FVector(600, 0, 100));
	// 처음에는 적의 등 뒤(시야각 밖)에 둔다.
	ATPSCharacterBase* ActivePlayer = SpawnPossessedPlayer(*World, Spawn, FVector(-1500, 0, 100));
	if (!Enemy || !AI || !DownedPlayer || !ActivePlayer)
	{
		AddError(TEXT("Downed target actors could not be spawned"));
		PDTestWorldUtils::DestroyTestWorld(World);
		return false;
	}
	AI->Possess(Enemy);
	UAISenseConfig_Sight* Sight = NewObject<UAISenseConfig_Sight>(AI->Perception);
	Sight->SightRadius = 3000.0f;
	Sight->LoseSightRadius = 3500.0f;
	Sight->PeripheralVisionAngleDegrees = 60.0f;
	Sight->DetectionByAffiliation.bDetectEnemies = true;
	Sight->DetectionByAffiliation.bDetectNeutrals = true;
	Sight->DetectionByAffiliation.bDetectFriendlies = true;
	AI->Perception->ConfigureSense(*Sight);

	Down(*DownedPlayer);
	TestTrue(TEXT("The first player is downed"), DownedPlayer->GetHealthComponent()->IsDowned());

	// 기절자는 보이지만(수집됨) 표적으로 고르지 않는다. 활동 가능한 표적이 없어도 대신 고르지 않는다.
	TArray<AActor*> Seen;
	AI->TargetSensing->CollectVisibleTargets(*AI, *Enemy, *AI->Perception, nullptr,
		[AI](AActor* Candidate) { return AI->IsHostile(Candidate); }, Seen);
	TestTrue(TEXT("The downed player is in sight (the check is not vacuous)"), Seen.Contains(DownedPlayer));
	TestFalse(TEXT("The player behind the enemy is out of sight"), Seen.Contains(ActivePlayer));
	AI->SelectVisibleTarget();
	TestNull(TEXT("A downed player alone is not selected as a fallback target"), AI->GetCurrentTarget());

	// 활동 가능한 플레이어가 보이면 그쪽을 고른다(기절자가 더 가까워도).
	ActivePlayer->SetActorLocation(FVector(1200, 200, 100));
	AI->SelectVisibleTarget();
	TestTrue(TEXT("An active player is selected over a closer downed player"), AI->GetCurrentTarget() == ActivePlayer);

	// 현재 표적이 기절하면 표적을 내려놓는다.
	Down(*ActivePlayer);
	TestTrue(TEXT("The second player is downed"), ActivePlayer->GetHealthComponent()->IsDowned());
	AI->SelectVisibleTarget();
	TestNull(TEXT("A current target that becomes downed is dropped"), AI->GetCurrentTarget());

	PDTestWorldUtils::DestroyTestWorld(World);
	return true;
}

#endif
