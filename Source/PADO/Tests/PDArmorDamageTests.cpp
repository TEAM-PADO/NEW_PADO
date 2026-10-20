#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"

#include "AbilitySystemComponent.h"
#include "GameplayEffect.h"
#include "PADO/AbilitySystem/Attribute/PDCombatAttributeSet.h"
#include "PADO/AbilitySystem/Attribute/PDHealthAttributeSet.h"
#include "PADO/AbilitySystem/Effect/PDExecCalc_Damage.h"
#include "PADO/AbilitySystem/Effect/PDGE_Damage.h"
#include "PADO/AbilitySystem/Tag/PDAbilityGameplayTags.h"
#include "PADO/Tests/PDCharacterTestUtils.h"
#include "PADO/Tests/PDTestWorldUtils.h"

namespace PDArmorDamageTests
{
	struct FWorldScope
	{
		FWorldContext* Context = nullptr;
		UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(Context);
		~FWorldScope() { PDTestWorldUtils::DestroyTestWorld(World); }
	};

	/** 체력을 100으로 되돌리고 피해 GE 하나를 적용한 뒤 실제로 줄어든 체력을 돌려준다. */
	float DealDamage(UAbilitySystemComponent& Source, UAbilitySystemComponent& Target, float Amount,
		float Penetration, FGameplayTag PartTag = FGameplayTag())
	{
		Target.SetNumericAttributeBase(UPDHealthAttributeSet::GetHealthAttribute(), 100.0f);
		const FGameplayEffectSpecHandle Spec = Source.MakeOutgoingSpec(UPDGE_Damage::StaticClass(), 1.0f, Source.MakeEffectContext());
		Spec.Data->SetSetByCallerMagnitude(TAG_PD_Data_Damage, Amount);
		Spec.Data->SetSetByCallerMagnitude(TAG_PD_Data_Damage_Penetration, Penetration);
		if (PartTag.IsValid())
		{
			Spec.Data->AddDynamicAssetTag(PartTag);
		}
		Source.ApplyGameplayEffectSpecToTarget(*Spec.Data.Get(), &Target);
		return 100.0f - Target.GetNumericAttribute(UPDHealthAttributeSet::GetHealthAttribute());
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDArmorFormulaTest,
	"PADO.Combat.Armor.Formula",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDArmorFormulaTest::RunTest(const FString& Parameters)
{
	// 15_다음_개발범위 5-4의 플레이어 몸통 피해 표와 같은 값이다.
	TestEqual(TEXT("맨몸은 원피해다."), UPDExecCalc_Damage::ApplyArmor(20.0f, 0.0f, 0.0f), 20.0f);
	TestEqual(TEXT("등급 1 차이는 절반이다."), UPDExecCalc_Damage::ApplyArmor(20.0f, 1.0f, 0.0f), 10.0f);
	TestEqual(TEXT("등급 2 차이는 4분의 1이다."), UPDExecCalc_Damage::ApplyArmor(20.0f, 2.0f, 0.0f), 5.0f);
	TestEqual(TEXT("등급 3 차이는 8분의 1이고 소수를 유지한다."), UPDExecCalc_Damage::ApplyArmor(20.0f, 3.0f, 0.0f), 2.5f);
	TestEqual(TEXT("관통력이 등급과 같으면 원피해다."), UPDExecCalc_Damage::ApplyArmor(25.0f, 1.0f, 1.0f), 25.0f);
	TestEqual(TEXT("관통력이 등급보다 높아도 피해가 늘지 않는다."), UPDExecCalc_Damage::ApplyArmor(30.0f, 1.0f, 2.0f), 30.0f);
	TestEqual(TEXT("3단계 조끼와 관통력 2는 절반이다."), UPDExecCalc_Damage::ApplyArmor(40.0f, 3.0f, 2.0f), 20.0f);
	TestEqual(TEXT("2단계 조끼와 관통력 1은 절반이다."), UPDExecCalc_Damage::ApplyArmor(25.0f, 2.0f, 1.0f), 12.5f);
	TestEqual(TEXT("음수 등급은 0으로 본다."), UPDExecCalc_Damage::ApplyArmor(20.0f, -2.0f, 0.0f), 20.0f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDArmorPartAndPenetrationTest,
	"PADO.Combat.Armor.PartAndPenetration",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDArmorPartAndPenetrationTest::RunTest(const FString& Parameters)
{
	using namespace PDArmorDamageTests;
	FWorldScope Scope;
	ATPSCharacterBase* Attacker = PDCharacterTestUtils::SpawnPlayerCharacter(Scope.World);
	ATPSCharacterBase* Victim = PDCharacterTestUtils::SpawnPlayerCharacter(Scope.World, FVector(500, 0, 0));
	if (!TestNotNull(TEXT("공격자를 만든다."), Attacker) || !TestNotNull(TEXT("피해자를 만든다."), Victim))
	{
		return false;
	}
	UAbilitySystemComponent& Source = *Attacker->GetAbilitySystemComponent();
	UAbilitySystemComponent& Target = *Victim->GetAbilitySystemComponent();

	TestEqual(TEXT("장비가 없으면 원피해다."), DealDamage(Source, Target, 40.0f, 0.0f), 40.0f);

	// 헬멧 1단계, 조끼 2단계다.
	Target.SetNumericAttributeBase(UPDCombatAttributeSet::GetHeadArmorGradeAttribute(), 1.0f);
	Target.SetNumericAttributeBase(UPDCombatAttributeSet::GetBodyArmorGradeAttribute(), 2.0f);
	TestEqual(TEXT("부위 없는 공격은 조끼 등급이다."), DealDamage(Source, Target, 40.0f, 0.0f), 10.0f);
	TestEqual(TEXT("머리 명중은 헬멧 등급이다."), DealDamage(Source, Target, 40.0f, 0.0f, TAG_PD_Damage_Part_Head), 20.0f);
	TestEqual(TEXT("관통력이 조끼 등급을 한 단계 줄인다."), DealDamage(Source, Target, 40.0f, 1.0f), 20.0f);
	TestEqual(TEXT("관통력이 헬멧 등급과 같으면 머리는 원피해다."), DealDamage(Source, Target, 40.0f, 1.0f, TAG_PD_Damage_Part_Head), 40.0f);
	TestEqual(TEXT("관통력이 높아도 원피해를 넘지 않는다."), DealDamage(Source, Target, 40.0f, 5.0f), 40.0f);
	TestEqual(TEXT("방어 무시 피해는 등급을 적용하지 않는다."), DealDamage(Source, Target, 40.0f, 0.0f, TAG_PD_Damage_IgnoreArmor), 40.0f);

	// 보스 공격처럼 Spec을 직접 만들지 않는 피해도 관통력을 받는다.
	Target.SetNumericAttributeBase(UPDHealthAttributeSet::GetHealthAttribute(), 100.0f);
	TestTrue(TEXT("공용 피해 함수로 피해를 준다."), UPDGE_Damage::ApplyDamage(Source, Target, 40.0f, Attacker, 2.0f));
	TestEqual(TEXT("관통력 2는 조끼 2단계를 그대로 통과한다."),
		Target.GetNumericAttribute(UPDHealthAttributeSet::GetHealthAttribute()), 60.0f);
	Target.SetNumericAttributeBase(UPDHealthAttributeSet::GetHealthAttribute(), 100.0f);
	UPDGE_Damage::ApplyDamage(Source, Target, 40.0f, Attacker);
	TestEqual(TEXT("관통력을 주지 않으면 0이다."),
		Target.GetNumericAttribute(UPDHealthAttributeSet::GetHealthAttribute()), 90.0f);
	return true;
}

#endif
