#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"

#include "Components/BoxComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "PADO/AbilitySystem/Attribute/PDCombatAttributeSet.h"
#include "PADO/AbilitySystem/Attribute/PDHealthAttributeSet.h"
#include "PADO/Character/PDHealthComponent.h"
#include "PADO/Tests/PDCharacterTestUtils.h"
#include "PADO/Tests/PDTestWorldUtils.h"

namespace PDFallDamageTests
{
	struct FWorldScope
	{
		FWorldContext* Context = nullptr;
		UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(Context);
		~FWorldScope() { PDTestWorldUtils::DestroyTestWorld(World); }
	};

	void Land(ATPSCharacterBase& Body, const FVector& Velocity)
	{
		Body.GetCharacterMovement()->Velocity = Velocity;
		Body.Landed(FHitResult());
	}

	float Health(const ATPSCharacterBase& Body)
	{
		return Body.GetAbilitySystemComponent()->GetNumericAttribute(UPDHealthAttributeSet::GetHealthAttribute());
	}

	void SetSpeed(ATPSCharacterBase& Body, const FName Name, float Value)
	{
		FindFProperty<FFloatProperty>(APDCharacterBase::StaticClass(), Name)->SetPropertyValue_InContainer(&Body, Value);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDFallDamageLandingTest,
	"PADO.Health.FallDamage.Landing",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDFallDamageLandingTest::RunTest(const FString& Parameters)
{
	using namespace PDFallDamageTests;
	FWorldScope Scope;
	ATPSCharacterBase* Body = PDCharacterTestUtils::SpawnPlayerCharacter(Scope.World);
	if (!TestNotNull(TEXT("Character with health"), Body)) return false;

	Land(*Body, FVector(5000.0f, 0.0f, -500.0f));
	TestEqual(TEXT("Horizontal speed does not turn a normal jump into fall damage"), Health(*Body), 100.0f);
	Land(*Body, FVector(0.0f, 0.0f, -900.0f));
	TestEqual(TEXT("The safe boundary does not damage"), Health(*Body), 100.0f);
	Land(*Body, FVector(0.0f, 0.0f, 1600.0f));
	TestEqual(TEXT("Upward motion does not damage"), Health(*Body), 100.0f);

	// Fall onto a real collision surface so CMC invokes Landed and then clears vertical velocity.
	AActor* Floor = Scope.World->SpawnActor<AActor>();
	UBoxComponent* Box = NewObject<UBoxComponent>(Floor);
	Floor->SetRootComponent(Box);
	Box->SetBoxExtent(FVector(1000.0f, 1000.0f, 10.0f));
	Box->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	Box->SetCollisionResponseToAllChannels(ECR_Block);
	Box->RegisterComponent();
	Floor->SetActorLocation(FVector(0.0f, 0.0f, -10.0f));
	UCharacterMovementComponent* Movement = Body->GetCharacterMovement();
	Movement->bRunPhysicsWithNoController = true;
	Movement->GravityScale = 0.0f; // Keep the exact impact speeds used by these boundary assertions.
	Body->SetActorLocation(FVector(0.0f, 0.0f, 100.0f));
	Movement->SetMovementMode(MOVE_Falling);
	Movement->Velocity = FVector(0.0f, 0.0f, -1250.0f);
	Movement->TickComponent(0.05f, LEVELTICK_All, nullptr);
	TestEqual(TEXT("A midpoint landing removes half maximum health"), Health(*Body), 50.0f);
	TestTrue(TEXT("A surviving character completes the walking transition"), Movement->IsMovingOnGround());
	TestEqual(TEXT("CMC clears vertical velocity after damage was evaluated"), Movement->Velocity.Z, 0.0);

	Body->SetActorLocation(FVector(0.0f, 0.0f, 100.0f));
	Movement->SetMovementMode(MOVE_Falling);
	Movement->Velocity = FVector(0.0f, 0.0f, -1600.0f);
	Movement->TickComponent(0.05f, LEVELTICK_All, nullptr);
	TestEqual(TEXT("The maximum damage boundary exhausts health"), Health(*Body), 0.0f);
	TestTrue(TEXT("Lethal falls use the existing death handling"), Body->IsDead());
	TestEqual(TEXT("Landing physics does not re-enable a dead character"),
		int32(Movement->MovementMode.GetValue()), int32(MOVE_None));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDFallDamageCombatAndContextTest,
	"PADO.Health.FallDamage.CombatAndContext",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDFallDamageCombatAndContextTest::RunTest(const FString& Parameters)
{
	using namespace PDFallDamageTests;
	FWorldScope Scope;
	ATPSCharacterBase* Body = PDCharacterTestUtils::SpawnPlayerCharacter(Scope.World);
	if (!TestNotNull(TEXT("Character with health"), Body)) return false;
	UPDAbilitySystemComponent* ASC = Body->GetPDAbilitySystemComponent();
	ASC->SetNumericAttributeBase(UPDHealthAttributeSet::GetMaxHealthAttribute(), 200.0f);
	ASC->SetNumericAttributeBase(UPDHealthAttributeSet::GetHealthAttribute(), 200.0f);
	ASC->SetNumericAttributeBase(UPDCombatAttributeSet::GetAttackPowerAttribute(), 500.0f);
	ASC->SetNumericAttributeBase(UPDCombatAttributeSet::GetHeadArmorGradeAttribute(), 3.0f);
	ASC->SetNumericAttributeBase(UPDCombatAttributeSet::GetBodyArmorGradeAttribute(), 3.0f);

	AActor* Instigator = nullptr;
	AActor* Causer = nullptr;
	int32 DamageEvents = 0;
	const UPDHealthAttributeSet* HealthSet = ASC->GetSet<UPDHealthAttributeSet>();
	int32 ArmorReductionSteps = -1;
	const FDelegateHandle Handle = HealthSet->OnDamaged.AddLambda(
		[&](const FPDDamageEvent& Event)
		{
			Instigator = Event.Instigator;
			Causer = Event.EffectCauser;
			ArmorReductionSteps = Event.ArmorReductionSteps;
			++DamageEvents;
		});
	Land(*Body, FVector(0.0f, 0.0f, -1250.0f));
	HealthSet->OnDamaged.Remove(Handle);
	TestEqual(TEXT("Damage scales with maximum health and ignores combat stats"), Health(*Body), 100.0f);
	TestEqual(TEXT("One landing emits one damage event"), DamageEvents, 1);
	TestEqual(TEXT("Fall damage is never reported as blocked by armor"), ArmorReductionSteps, 0);
	TestEqual(TEXT("The player's ASC owner is the logical instigator"), Instigator, ASC->GetOwnerActor());
	TestEqual(TEXT("The falling body is the effect causer"), Causer, static_cast<AActor*>(Body));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDFallDamageSettingsAndAuthorityTest,
	"PADO.Health.FallDamage.SettingsAndAuthority",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDFallDamageSettingsAndAuthorityTest::RunTest(const FString& Parameters)
{
	using namespace PDFallDamageTests;
	FWorldScope Scope;
	ATPSCharacterBase* Body = PDCharacterTestUtils::SpawnPlayerCharacter(Scope.World);
	if (!TestNotNull(TEXT("Character with health"), Body)) return false;

	for (const ENetRole Role : { ROLE_AutonomousProxy, ROLE_SimulatedProxy })
	{
		Body->SetRole(Role);
		Land(*Body, FVector(0.0f, 0.0f, -8000.0f));
		TestEqual(TEXT("Client landing callbacks never apply damage"), Health(*Body), 100.0f);
	}
	Body->SetRole(ROLE_Authority);
	FBoolProperty* Enabled = FindFProperty<FBoolProperty>(APDCharacterBase::StaticClass(), TEXT("bEnableFallDamage"));
	Enabled->SetPropertyValue_InContainer(Body, false);
	Land(*Body, FVector(0.0f, 0.0f, -8000.0f));
	TestEqual(TEXT("Fall damage can be disabled per character class"), Health(*Body), 100.0f);
	Enabled->SetPropertyValue_InContainer(Body, true);
	SetSpeed(*Body, TEXT("SafeLandingSpeed"), 300.0f);
	SetSpeed(*Body, TEXT("MaxDamageLandingSpeed"), 500.0f);
	Land(*Body, FVector(0.0f, 0.0f, -400.0f));
	TestEqual(TEXT("Authored thresholds control damage"), Health(*Body), 50.0f);

	SetSpeed(*Body, TEXT("SafeLandingSpeed"), 600.0f);
	SetSpeed(*Body, TEXT("MaxDamageLandingSpeed"), 300.0f);
	Land(*Body, FVector(0.0f, 0.0f, -600.0f));
	TestEqual(TEXT("Reversed thresholds preserve the safe range"), Health(*Body), 50.0f);
	Land(*Body, FVector(0.0f, 0.0f, -601.0f));
	TestEqual(TEXT("Reversed thresholds yield full damage beyond the safe range"), Health(*Body), 0.0f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDFallDamageDownedAndGravityTest,
	"PADO.Health.FallDamage.DownedAndGravity",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDFallDamageDownedAndGravityTest::RunTest(const FString& Parameters)
{
	using namespace PDFallDamageTests;
	FWorldScope Scope;
	ATPSCharacterBase* Body = PDCharacterTestUtils::SpawnPlayerCharacter(Scope.World);
	if (!TestNotNull(TEXT("Character with health"), Body)) return false;
	Body->GetCharacterMovement()->SetGravityDirection(FVector(0.0f, -1.0f, 0.0f));
	Land(*Body, FVector(0.0f, -1250.0f, 4000.0f));
	TestEqual(TEXT("Custom gravity uses its falling axis rather than world Z"), Health(*Body), 50.0f);

	UPDHealthComponent* HealthComponent = Body->GetHealthComponent();
	FindFProperty<FBoolProperty>(UPDHealthComponent::StaticClass(), TEXT("bCanBeDowned"))
		->SetPropertyValue_InContainer(HealthComponent, true);
	Land(*Body, FVector(0.0f, -8000.0f, 0.0f));
	TestTrue(TEXT("Characters that support downed state are downed by lethal falls"), HealthComponent->IsDowned());
	TestEqual(TEXT("Over-threshold damage is clamped to maximum health"), Health(*Body), 0.0f);
	TestFalse(TEXT("A lethal fall does not skip the configured downed state"), Body->IsDead());
	return true;
}

#endif
