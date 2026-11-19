#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "Tests/PDTestWorldUtils.h"
#include "AI/RangedEnemy/PDRangedEnemy.h"
#include "PDRangedEnemySignalTestReceiver.h"
#include "AbilitySystem/Attribute/PDHealthAttributeSet.h"
#include "AbilitySystem/Component/PDAbilitySystemComponent.h"
#include "AbilitySystem/Effect/PDGE_Damage.h"
#include "AbilitySystem/Tag/PDAbilityGameplayTags.h"
#include "Character/PDHealthComponent.h"
#include "Character/Struct/PDLifeStateChangedMessage.h"
#include "Character/Tag/PDCharacterGameplayTags.h"
#include "Engine/GameInstance.h"
#include "GameFramework/PlayerState.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDRangedEnemyDamageSignalsTest, "PADO.AI.RangedEnemy.DamageSignals",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDRangedEnemyDamageSignalsTest::RunTest(const FString& Parameters)
{
	UGameInstance* Instance = NewObject<UGameInstance>(GEngine);
	Instance->AddToRoot();
	Instance->InitializeStandalone();
	UWorld* World = Instance->GetWorld();
	ON_SCOPE_EXIT { Instance->Shutdown(); PDTestWorldUtils::DestroyTestWorld(World); Instance->RemoveFromRoot(); };
	if (!TestNotNull(TEXT("Signal test world"), World)) return false;
	World->InitializeActorsForPlay(FURL());
	FActorSpawnParameters Spawn;
	Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	APlayerState* First = World->SpawnActor<APlayerState>();
	APlayerState* Second = World->SpawnActor<APlayerState>();
	if (!First || !Second) return false;
	const auto SpawnVictim = [&]()
	{
		APDRangedEnemy* Enemy = World->SpawnActor<APDRangedEnemy>(Spawn);
		if (Enemy)
		{
			Enemy->DispatchBeginPlay();
			if (UPDAbilitySystemComponent* ASC = Enemy->GetPDAbilitySystemComponent())
			{
				ASC->SetNumericAttributeBase(UPDHealthAttributeSet::GetMaxHealthAttribute(), 100.0f);
				ASC->SetNumericAttributeBase(UPDHealthAttributeSet::GetHealthAttribute(), 100.0f);
			}
		}
		return Enemy;
	};
	const auto Observe = [](APDRangedEnemy* Enemy)
	{
		auto* Receiver = NewObject<UPDRangedEnemySignalTestReceiver>(Enemy);
		Enemy->OnEnemyDamaged.AddDynamic(Receiver, &UPDRangedEnemySignalTestReceiver::HandleDamage);
		Enemy->OnEnemyDied.AddDynamic(Receiver, &UPDRangedEnemySignalTestReceiver::HandleDeath);
		return Receiver;
	};
	const auto ApplyDamage = [](APDRangedEnemy* Enemy, AActor* Source, float Amount)
	{
		UPDAbilitySystemComponent* ASC = Enemy->GetPDAbilitySystemComponent();
		if (!ASC) return false;
		FGameplayEffectContextHandle Context = ASC->MakeEffectContext();
		Context.AddInstigator(Source, nullptr);
		FGameplayEffectSpecHandle Spec = ASC->MakeOutgoingSpec(UPDGE_Damage::StaticClass(), 1.0f, Context);
		if (!Spec.IsValid()) return false;
		Spec.Data->SetSetByCallerMagnitude(TAG_PD_Data_Damage, Amount);
		ASC->ApplyGameplayEffectSpecToSelf(*Spec.Data.Get());
		return true;
	};

	APDRangedEnemy* Enemy = SpawnVictim();
	if (!Enemy) return false;
	UPDRangedEnemySignalTestReceiver* Receiver = Observe(Enemy);
	TestTrue(TEXT("Server registers for actual life-state messages"), Enemy->LifeStateMessageHandle.IsValid());
	if (!TestTrue(TEXT("Nonlethal damage executes"), ApplyDamage(Enemy, First, 10.0f))) return false;
	TestEqual(TEXT("Actual damage is notified once"), Receiver->DamageCount, 1);
	TestEqual(TEXT("Actual health loss is reported"), Receiver->LastDamage, 10.0f);
	TestTrue(TEXT("A player without a pawn retains logical identity"), Receiver->DamageSource == First);
	TestEqual(TEXT("Nonlethal hit does not announce death"), Receiver->DeathCount, 0);
	if (!TestTrue(TEXT("Lethal damage executes"), ApplyDamage(Enemy, Second, 150.0f))) return false;
	TestEqual(TEXT("Lethal hit announces death once"), Receiver->DeathCount, 1);
	TestTrue(TEXT("The final attacker is used, not the earlier attacker"), Receiver->Killer == Second);
	TestEqual(TEXT("Lethal damage is also reported"), Receiver->DamageCount, 2);
	TestEqual(TEXT("Overkill reports only remaining health"), Receiver->LastDamage, 90.0f);
	TestFalse(TEXT("The same enemy cannot be killed twice"), Enemy->GetHealthComponent()->Kill(First, nullptr));
	FPDLifeStateChangedMessage Repeated;
	Repeated.Character = Enemy;
	Repeated.NewState = EPDLifeState::Dead;
	Repeated.Instigator = First;
	UGameplayMessageSubsystem::Get(Instance).BroadcastMessage(TAG_PD_Message_Character_LifeStateChanged, Repeated);
	TestEqual(TEXT("Repeated life-state messages do not duplicate notification"), Receiver->DeathCount, 1);

	APDRangedEnemy* Direct = SpawnVictim();
	APDRangedEnemy* Environment = SpawnVictim();
	if (!Direct || !Environment) return false;
	UPDRangedEnemySignalTestReceiver* DirectReceiver = Observe(Direct);
	UPDRangedEnemySignalTestReceiver* EnvironmentReceiver = Observe(Environment);
	TestTrue(TEXT("Direct Health Kill works"), Direct->GetHealthComponent()->Kill(Second, nullptr));
	TestTrue(TEXT("Direct Kill keeps its own killer"), DirectReceiver->DeathCount == 1 && DirectReceiver->Killer == Second);
	ApplyDamage(Environment, First, 10.0f);
	TestTrue(TEXT("Environmental death works"), Environment->GetHealthComponent()->Kill(nullptr, nullptr));
	TestTrue(TEXT("Environmental death does not credit the earlier attacker"),
		EnvironmentReceiver->DeathCount == 1 && !EnvironmentReceiver->Killer.IsValid());
	TestFalse(TEXT("Dead enemies stop listening for life-state messages"), Direct->LifeStateMessageHandle.IsValid());
	APDRangedEnemy* Ending = SpawnVictim();
	if (!Ending) return false;
	TestTrue(TEXT("Living enemy is subscribed before EndPlay"), Ending->LifeStateMessageHandle.IsValid());
	Ending->Destroy();
	TestFalse(TEXT("EndPlay removes a living enemy's message listener"), Ending->LifeStateMessageHandle.IsValid());
	return true;
}

#endif
