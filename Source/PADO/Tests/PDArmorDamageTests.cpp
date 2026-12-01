#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"

#include "AbilitySystemComponent.h"
#include "GameplayEffect.h"
#include "PADO/AbilitySystem/Attribute/PDCombatAttributeSet.h"
#include "PADO/AbilitySystem/Attribute/PDHealthAttributeSet.h"
#include "PADO/AbilitySystem/Effect/PDExecCalc_Damage.h"
#include "PADO/AbilitySystem/Effect/PDGE_Damage.h"
#include "PADO/AbilitySystem/Tag/PDAbilityGameplayTags.h"
#include "PADO/AbilitySystem/Targeting/PDTargetingCollision.h"
#include "PADO/AI/RangedEnemy/PDRangedEnemy.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "PADO/Character/PDHealthComponent.h"
#include "PADO/Core/PDCollisionChannels.h"
#include "PADO/Tests/PDCharacterTestUtils.h"
#include "PADO/Tests/PDTestWorldUtils.h"
#include "PhysicsEngine/PhysicsAsset.h"
#include "PhysicsEngine/BodyInstance.h"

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

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDArmorDamageEventTest,
	"PADO.Combat.Armor.DamageEvent",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDArmorDamageEventTest::RunTest(const FString& Parameters)
{
	using namespace PDArmorDamageTests;
	// 피해 알림이 서버 피해 계산의 방어 횟수와 처치 여부를 그대로 담는지 본다. 명중 표시의 "막힘"이 이 값을 쓴다.
	FWorldScope Scope;
	ATPSCharacterBase* Attacker = PDCharacterTestUtils::SpawnPlayerCharacter(Scope.World);
	ATPSCharacterBase* Victim = PDCharacterTestUtils::SpawnPlayerCharacter(Scope.World, FVector(500, 0, 0));
	if (!TestNotNull(TEXT("공격자를 만든다."), Attacker) || !TestNotNull(TEXT("피해자를 만든다."), Victim))
	{
		return false;
	}
	UAbilitySystemComponent& Source = *Attacker->GetAbilitySystemComponent();
	UAbilitySystemComponent& Target = *Victim->GetAbilitySystemComponent();
	const UPDHealthAttributeSet* HealthSet = Target.GetSet<UPDHealthAttributeSet>();
	if (!TestNotNull(TEXT("피해자에게 체력 세트가 있다."), HealthSet))
	{
		return false;
	}

	int32 Events = 0;
	int32 Steps = -1;
	float EventDamage = 0.0f;
	bool bDepleted = false;
	const FDelegateHandle Handle = HealthSet->OnDamaged.AddLambda([&](const FPDDamageEvent& Event)
	{
		++Events;
		Steps = Event.ArmorReductionSteps;
		EventDamage = Event.Damage;
		bDepleted = Event.DepletedHealth();
	});

	// 헬멧 1단계, 조끼 2단계다.
	Target.SetNumericAttributeBase(UPDCombatAttributeSet::GetHeadArmorGradeAttribute(), 1.0f);
	Target.SetNumericAttributeBase(UPDCombatAttributeSet::GetBodyArmorGradeAttribute(), 2.0f);
	DealDamage(Source, Target, 40.0f, 0.0f, TAG_PD_Damage_Part_Head);
	TestEqual(TEXT("헬멧 1단계에 막힌 머리 명중은 방어 1회다."), Steps, 1);
	TestEqual(TEXT("알림의 피해량은 방어 후 피해다."), EventDamage, 20.0f);
	DealDamage(Source, Target, 40.0f, 0.0f);
	TestEqual(TEXT("조끼 2단계에 막힌 몸통 명중은 방어 2회다."), Steps, 2);
	TestEqual(TEXT("미리 구한 몸통 방어 횟수가 서버 결과와 같다."), UPDExecCalc_Damage::GetArmorReductionSteps(Target, false, 0.0f), Steps);
	DealDamage(Source, Target, 40.0f, 1.0f);
	TestEqual(TEXT("관통력 1은 조끼 방어를 1회로 줄인다."), Steps, 1);
	TestEqual(TEXT("미리 구한 값도 관통력을 반영한다."), UPDExecCalc_Damage::GetArmorReductionSteps(Target, false, 1.0f), Steps);
	DealDamage(Source, Target, 40.0f, 1.0f, TAG_PD_Damage_Part_Head);
	TestEqual(TEXT("관통력이 헬멧 등급과 같으면 막히지 않는다."), Steps, 0);
	TestEqual(TEXT("미리 구한 머리 방어 횟수가 서버 결과와 같다."), UPDExecCalc_Damage::GetArmorReductionSteps(Target, true, 1.0f), Steps);
	DealDamage(Source, Target, 40.0f, 0.0f, TAG_PD_Damage_IgnoreArmor);
	TestEqual(TEXT("방어 무시 피해는 막히지 않는다."), Steps, 0);
	TestFalse(TEXT("체력이 남으면 처치가 아니다."), bDepleted);

	// 죽은 대상은 피해를 받지 않는다. 그때 방어 횟수가 남아 다음 알림에 섞이면 안 된다.
	Target.AddLooseGameplayTag(TAG_PD_State_Dead);
	const int32 EventsBeforeDead = Events;
	DealDamage(Source, Target, 40.0f, 0.0f);
	TestEqual(TEXT("죽은 대상은 피해 알림을 내지 않는다."), Events, EventsBeforeDead);
	TestEqual(TEXT("죽은 대상에게 막힌 방어 횟수는 남지 않는다."),
		Target.GetNumericAttribute(UPDHealthAttributeSet::GetArmorReductionStepsAttribute()), 0.0f);
	Target.RemoveLooseGameplayTag(TAG_PD_State_Dead);
	DealDamage(Source, Target, 40.0f, 0.0f, TAG_PD_Damage_IgnoreArmor);
	TestEqual(TEXT("다음 피해 알림에 앞의 방어 횟수가 섞이지 않는다."), Steps, 0);

	Target.SetNumericAttributeBase(UPDHealthAttributeSet::GetHealthAttribute(), 100.0f);
	const FGameplayEffectSpecHandle Lethal = Source.MakeOutgoingSpec(UPDGE_Damage::StaticClass(), 1.0f, Source.MakeEffectContext());
	Lethal.Data->SetSetByCallerMagnitude(TAG_PD_Data_Damage, 1000.0f);
	Lethal.Data->AddDynamicAssetTag(TAG_PD_Damage_IgnoreArmor);
	Source.ApplyGameplayEffectSpecToTarget(*Lethal.Data.Get(), &Target);
	TestTrue(TEXT("체력을 0으로 만든 피해는 처치다."), bDepleted);
	bDepleted = false;
	Source.ApplyGameplayEffectSpecToTarget(*Lethal.Data.Get(), &Target);
	TestFalse(TEXT("이미 체력이 0인 대상에게 다시 처치가 나가지 않는다."), bDepleted);
	HealthSet->OnDamaged.Remove(Handle);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDVisibleBodyTakesBulletsTest,
	"PADO.Combat.HitZone.VisibleBodyTakesBullets",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDVisibleBodyTakesBulletsTest::RunTest(const FString& Parameters)
{
	using namespace PDArmorDamageTests;
	FWorldScope Scope;
	ATPSCharacterBase* Character = PDCharacterTestUtils::SpawnPlayerCharacter(Scope.World);
	ATPSCharacterBase* Plain = PDCharacterTestUtils::SpawnPlayerCharacter(Scope.World, FVector(300, 0, 0));
	if (!TestNotNull(TEXT("보이는 몸이 따로 있는 캐릭터를 만든다."), Character) || !TestNotNull(TEXT("보이는 몸이 원본인 캐릭터를 만든다."), Plain))
	{
		return false;
	}

	// BP_PADOPlayer처럼 애니메이션 원본 아래에 보이는 몸을 두고 Health가 그 몸을 가리키게 한다.
	USkeletalMeshComponent* Driver = Character->GetMesh();
	USkeletalMeshComponent* Body = NewObject<USkeletalMeshComponent>(Character, TEXT("Body"));
	Body->SetupAttachment(Driver);
	Body->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Body->SetPhysicsAsset(NewObject<UPhysicsAsset>(Body));
	Character->AddInstanceComponent(Body);
	Body->RegisterComponent();
	UPDHealthComponent* Health = Character->GetHealthComponent();
	FStructProperty* Reference = FindFProperty<FStructProperty>(UPDHealthComponent::StaticClass(), TEXT("RagdollMeshComponent"));
	Reference->ContainerPtrToValuePtr<FComponentReference>(Health)->PathToComponent = TEXT("Body");
	if (!TestTrue(TEXT("Health가 보이는 몸을 가리킨다."), Health->GetRagdollMesh() == Body))
	{
		return false;
	}

	const ECollisionResponse DriverVisibility = Driver->GetCollisionResponseToChannel(ECC_Visibility);
	const ECollisionEnabled::Type DriverEnabled = Driver->GetCollisionEnabled();
	Character->DispatchBeginPlay();
	TestEqual(TEXT("숨긴 원본은 총알을 통과시킨다."), Driver->GetCollisionResponseToChannel(PDCollisionChannel::Weapon), ECR_Ignore);
	TestEqual(TEXT("원본의 다른 채널 반응은 그대로다."), Driver->GetCollisionResponseToChannel(ECC_Visibility), DriverVisibility);
	TestEqual(TEXT("원본의 충돌 켜짐 상태는 그대로다."), Driver->GetCollisionEnabled(), DriverEnabled);
	TestEqual(TEXT("보이는 몸은 질의 충돌만 켠다."), Body->GetCollisionEnabled(), ECollisionEnabled::QueryOnly);
	TestEqual(TEXT("보이는 몸은 총알을 막는다."), Body->GetCollisionResponseToChannel(PDCollisionChannel::Weapon), ECR_Block);
	// 총기 판정은 막은 컴포넌트의 오브젝트 타입으로 대상을 가린다. 다르면 몸이 벽처럼 탄을 멈춘다.
	TestEqual(TEXT("보이는 몸은 원본과 같은 오브젝트 타입이다."), Body->GetCollisionObjectType(), Driver->GetCollisionObjectType());
	TestTrue(TEXT("총기 판정(Pawn 대상)이 보이는 몸에 맞은 탄을 명중으로 본다."), PDTargetingCollision::IsTargetObjectType(
		Body, FCollisionObjectQueryParams(TArray<TEnumAsByte<EObjectTypeQuery>>{ UEngineTypes::ConvertToObjectType(ECC_Pawn) })));
	TestEqual(TEXT("보이는 몸은 시야를 막지 않는다."), Body->GetCollisionResponseToChannel(ECC_Visibility), ECR_Ignore);
	TestEqual(TEXT("보이는 몸은 카메라를 막지 않는다."), Body->GetCollisionResponseToChannel(ECC_Camera), ECR_Ignore);
	TestEqual(TEXT("보이는 몸은 다른 몸과 부딪히지 않는다."), Body->GetCollisionResponseToChannel(ECC_Pawn), ECR_Ignore);
	TestTrue(TEXT("서버는 화면 밖에서도 보이는 몸의 자세를 갱신한다."),
		Body->VisibilityBasedAnimTickOption == EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones);

	Plain->DispatchBeginPlay();
	TestEqual(TEXT("보이는 몸이 원본과 같으면 원본이 계속 총알을 받는다."),
		Plain->GetMesh()->GetCollisionResponseToChannel(PDCollisionChannel::Weapon), ECR_Block);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDCarcassRaiderHitZoneTest,
	"PADO.Combat.HitZone.CarcassRaiders",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDCarcassRaiderHitZoneTest::RunTest(const FString& Parameters)
{
	PDArmorDamageTests::FWorldScope Scope;
	if (!TestNotNull(TEXT("사격 판정 월드"), Scope.World)) return false;
	const TCHAR* RaiderClasses[] = {
		TEXT("/Game/PADO/AI/BluePrints/Raider/BP_PDRaider.BP_PDRaider_C"),
		TEXT("/Game/PADO/AI/BluePrints/Raider/BP_PDRaiderBoss.BP_PDRaiderBoss_C")
	};
	for (int32 Index = 0; Index < UE_ARRAY_COUNT(RaiderClasses); ++Index)
	{
		UClass* Class = LoadClass<APDRangedEnemy>(nullptr, RaiderClasses[Index]);
		if (!TestNotNull(RaiderClasses[Index], Class)) continue;
		const FTransform Spawn(FVector(0, Index * 600, 100));
		APDRangedEnemy* Raider = Scope.World->SpawnActorDeferred<APDRangedEnemy>(Class, Spawn,
			nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
		if (!TestNotNull(Class->GetName(), Raider)) continue;
		Raider->AutoPossessAI = EAutoPossessAI::Disabled;
		Raider->FinishSpawning(Spawn);
		Raider->DispatchBeginPlay();

		USkeletalMeshComponent* Body = Raider->GetHealthComponent()->GetRagdollMesh();
		if (!TestNotNull(Class->GetName() + TEXT("의 피격 메시"), Body)) continue;
		TestEqual(Class->GetName() + TEXT("의 이동 캡슐은 탄을 통과시킨다."),
			Raider->GetCapsuleComponent()->GetCollisionResponseToChannel(PDCollisionChannel::Weapon), ECR_Ignore);
		for (const FName Bone : {FName(TEXT("head")), FName(TEXT("spine_04"))})
		{
			const FString Label = FString::Printf(TEXT("%s %s"), *Class->GetName(), *Bone.ToString());
			const FBodyInstance* Part = Body->GetBodyInstance(Bone);
			if (!TestNotNull(Label + TEXT(" 물리 바디"), Part)) continue;
			const FVector Center = Part->GetBodyBounds().GetCenter();
			FHitResult Hit;
			const FCollisionQueryParams Query(SCENE_QUERY_STAT(CarcassRaiderHitZone), true);
			const bool bHit = Scope.World->LineTraceSingleByChannel(Hit,
				Center + Raider->GetActorForwardVector() * 180.0f, Center, PDCollisionChannel::Weapon, Query);
			if (!TestTrue(Label + TEXT("에 총기 트레이스가 닿는다."), bHit && Hit.GetComponent() == Body)) continue;
			TestEqual(Label + TEXT("의 서버 피해 부위가 일치한다."),
				APDCharacterBase::IsHeadHit(Raider, Hit), Bone == TEXT("head"));
		}
	}
	return true;
}

#endif
