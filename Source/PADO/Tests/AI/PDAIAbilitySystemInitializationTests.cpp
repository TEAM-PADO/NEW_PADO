#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "AbilitySystemGlobals.h"
#include "AI/RangedEnemy/PDRangedEnemy.h"
#include "AbilitySystem/Attribute/PDCombatAttributeSet.h"
#include "AbilitySystem/Component/PDAbilitySystemComponent.h"
#include "Tests/PDTestWorldUtils.h"

namespace PDAIAbilitySystemInitializationTests
{
	struct FWorldScope
	{
		FWorldContext* Context = nullptr;
		UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(Context);
		~FWorldScope() { PDTestWorldUtils::DestroyTestWorld(World); }
	};

	// RepNotify의 OldValue 매개변수와 같은 레이아웃이다. 공용 AttributeSet은 수정하지 않는다.
	struct FRepNotifyParams
	{
		FGameplayAttributeData OldValue;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDAIInitialAttributeReplicationTest,
	"PADO.AI.AbilitySystem.BeforeBeginPlayReplication",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDAIInitialAttributeReplicationTest::RunTest(const FString& Parameters)
{
	using namespace PDAIAbilitySystemInitializationTests;
	FWorldScope Scope;
	if (!TestNotNull(TEXT("Initialized test world"), Scope.World)) return false;
	FActorSpawnParameters Spawn;
	Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	APDRangedEnemy* Enemy = Scope.World->SpawnActor<APDRangedEnemy>(Spawn);
	if (!TestNotNull(TEXT("Ranged enemy"), Enemy)) return false;

	// 컴포넌트는 초기화됐지만 AI의 BeginPlay·PossessedBy는 아직 실행되지 않은 복제 수신 구간이다.
	if (!TestFalse(TEXT("Enemy has not begun play"), Enemy->HasActorBegunPlay())
		|| !TestNull(TEXT("Enemy has no controller"), Enemy->GetController())
		|| !TestNull(TEXT("Common gameplay initialization has not linked its ASC yet"), Enemy->GetPDAbilitySystemComponent()))
	{
		return false;
	}
	UPDAbilitySystemComponent* ASC = Enemy->FindComponentByClass<UPDAbilitySystemComponent>();
	if (!TestNotNull(TEXT("Owned ASC already exists"), ASC)) return false;
	APDCharacterBase* SharedBody = Enemy;
	// 회귀 시 assert를 발생시키는 OnRep에 진입하기 전에 테스트 실패로 종료한다.
	if (!TestTrue(TEXT("Base interface dispatch returns owned ASC before BeginPlay"), SharedBody->GetAbilitySystemComponent() == ASC)
		|| !TestTrue(TEXT("GAS owner lookup returns owned ASC before BeginPlay"),
			UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Enemy) == ASC))
	{
		return false;
	}
	UPDCombatAttributeSet* Combat = const_cast<UPDCombatAttributeSet*>(ASC->GetSet<UPDCombatAttributeSet>());
	if (!TestNotNull(TEXT("Combat attributes registered on ASC"), Combat)
		|| !TestTrue(TEXT("AttributeSet resolves its ASC before BeginPlay"), Combat->GetOwningAbilitySystemComponent() == ASC))
	{
		return false;
	}

	const auto ReplicateArmor = [this, ASC, Combat](bool bBody, float NewValue)
	{
		const FGameplayAttribute Attribute = bBody
			? UPDCombatAttributeSet::GetBodyArmorGradeAttribute() : UPDCombatAttributeSet::GetHeadArmorGradeAttribute();
		FRepNotifyParams Params{bBody ? Combat->BodyArmorGrade : Combat->HeadArmorGrade};
		UFunction* Notify = Combat->FindFunction(bBody ? TEXT("OnRep_BodyArmorGrade") : TEXT("OnRep_HeadArmorGrade"));
		if (!TestNotNull(TEXT("Armor RepNotify function"), Notify)) return false;
		int32 Notifications = 0;
		float ReportedOldValue = -1.0f;
		float ReportedNewValue = -1.0f;
		FOnGameplayAttributeValueChange& Delegate = ASC->GetGameplayAttributeValueChangeDelegate(Attribute);
		const FDelegateHandle Handle = Delegate.AddLambda([&](const FOnAttributeChangeData& Data)
		{
			++Notifications;
			ReportedOldValue = Data.OldValue;
			ReportedNewValue = Data.NewValue;
		});
		// 네트워크가 필드를 덮어쓴 뒤 OnRep를 호출하는 순서를 재현한다. 실제 패킷을 보내지는 않는다.
		if (bBody) Combat->InitBodyArmorGrade(NewValue);
		else Combat->InitHeadArmorGrade(NewValue);
		Combat->ProcessEvent(Notify, &Params);
		Delegate.Remove(Handle);
		const bool bNotified = TestEqual(TEXT("RepNotify reaches GAS change delegate exactly once"), Notifications, 1);
		const bool bOldValue = TestEqual(TEXT("GAS receives previous armor grade"), ReportedOldValue, Params.OldValue.GetCurrentValue());
		const bool bNewValue = TestEqual(TEXT("GAS receives replicated armor grade"), ReportedNewValue, NewValue);
		return bNotified && bOldValue && bNewValue;
	};
	if (!ReplicateArmor(true, 3.0f) || !ReplicateArmor(false, 2.0f)) return false;
	TestFalse(TEXT("Attribute notifications do not begin actor play"), Enemy->HasActorBegunPlay());
	TestNull(TEXT("Attribute notifications do not initialize common gameplay bindings"), Enemy->GetPDAbilitySystemComponent());

	Enemy->DispatchBeginPlay();
	TestTrue(TEXT("BeginPlay still runs normal AI initialization"), Enemy->HasActorBegunPlay());
	TestTrue(TEXT("Gameplay reference links the same owned ASC"), Enemy->GetPDAbilitySystemComponent() == ASC);
	TestEqual(TEXT("BeginPlay preserves replicated body armor"), Combat->GetBodyArmorGrade(), 3.0f);
	TestEqual(TEXT("BeginPlay preserves replicated head armor"), Combat->GetHeadArmorGrade(), 2.0f);
	Enemy->InitializeAbilitySystem(ASC, Enemy);
	TestTrue(TEXT("Repeated initialization preserves ASC owner lookup"), Combat->GetOwningAbilitySystemComponent() == ASC);
	return ReplicateArmor(true, 1.0f);
}

#endif
