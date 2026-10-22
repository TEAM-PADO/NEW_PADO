#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/CollisionProfile.h"
#include "GameFramework/ProjectileMovementComponent.h"
#include "Perception/AISense_Hearing.h"
#include "TPSCharacterBase.h"
#include "PADO/AbilitySystem/Attribute/PDHealthAttributeSet.h"
#include "PADO/AbilitySystem/Component/PDAbilitySystemComponent.h"
#include "PADO/AbilitySystem/Definition/PDSingleActionDefinition.h"
#include "PADO/AbilitySystem/Effect/PDGE_Damage.h"
#include "PADO/AbilitySystem/Fragment/PDActionExecutionContext.h"
#include "PADO/AbilitySystem/Fragment/PDApplyGameplayEffectFragment.h"
#include "PADO/AbilitySystem/Fragment/PDExecuteGameplayCueFragment.h"
#include "PADO/AbilitySystem/Fragment/PDReportNoiseFragment.h"
#include "PADO/AbilitySystem/Fragment/PDThrowProjectileFragment.h"
#include "PADO/AbilitySystem/Projectile/PDActionProjectile.h"
#include "PADO/AbilitySystem/Tag/PDAbilityGameplayTags.h"
#include "PADO/Item/Definition/PDItemDefinition.h"
#include "PADO/Item/Fragment/PDConsumeInventoryItemFragment.h"
#include "PADO/Item/Trait/PDItemQuickslotTrait.h"
#include "PADO/Tests/PDCharacterTestUtils.h"
#include "PADO/Tests/PDTestWorldUtils.h"

namespace PDNoiseTests
{
	TArray<FAINoiseEvent>* GetNoiseEvents(UWorld& World);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDExplosionFalloffConfigTest,
	"PADO.Item.Grenade.FalloffConfig",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDExplosionFalloffConfigTest::RunTest(const FString& Parameters)
{
	FPDProjectileExplosionConfigStruct Explosion;
	FString Error;
	TestEqual(TEXT("기본값은 거리 감소가 없다."), Explosion.ResolveDamageScale(Explosion.ExplosionRadius), 1.0f);

	// Consumables.csv 수류탄: 1.5m 안 전량, 5m 경계 120 → 30.
	Explosion.ExplosionRadius = 500.0f;
	Explosion.FullDamageRadius = 150.0f;
	Explosion.EdgeDamageScale = 0.25f;
	TestTrue(TEXT("수류탄 설정은 유효하다."), Explosion.Validate(Error));
	TestEqual(TEXT("1.5m 안은 전량이다."), Explosion.ResolveDamageScale(100.0f), 1.0f);
	TestEqual(TEXT("1.5m 경계도 전량이다."), Explosion.ResolveDamageScale(150.0f), 1.0f);
	TestEqual(TEXT("3.25m는 120에서 75다."), Explosion.ResolveDamageScale(325.0f) * 120.0f, 75.0f, 0.001f);
	TestEqual(TEXT("5m는 30이다."), Explosion.ResolveDamageScale(500.0f) * 120.0f, 30.0f, 0.001f);

	Explosion.FullDamageRadius = 600.0f;
	TestFalse(TEXT("전량 반경은 폭발 반경을 넘을 수 없다."), Explosion.Validate(Error));
	Explosion.FullDamageRadius = 150.0f;
	Explosion.EdgeDamageScale = 1.5f;
	TestFalse(TEXT("가장자리 배율은 1 이하다."), Explosion.Validate(Error));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDExplosionDistanceDamageTest,
	"PADO.Item.Grenade.DistanceWallAndThrower",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDExplosionDistanceDamageTest::RunTest(const FString& Parameters)
{
	FWorldContext* WorldContext = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(WorldContext);
	if (!TestNotNull(TEXT("테스트 World를 만든다."), World))
	{
		return false;
	}
	const auto Health = [](const ATPSCharacterBase* Body)
	{
		return Body->GetPDAbilitySystemComponent()->GetNumericAttribute(UPDHealthAttributeSet::GetHealthAttribute());
	};

	// 투사체는 원점에서 터진다. 거리는 대상 중심까지다. 서로 가리지 않게 방향을 나눈다.
	ATPSCharacterBase* Thrower = PDCharacterTestUtils::SpawnPlayerCharacter(World, FVector(-100, 0, 0));
	ATPSCharacterBase* Near = PDCharacterTestUtils::SpawnPlayerCharacter(World, FVector(100, 0, 0));
	ATPSCharacterBase* Middle = PDCharacterTestUtils::SpawnPlayerCharacter(World, FVector(0, 325, 0));
	ATPSCharacterBase* Edge = PDCharacterTestUtils::SpawnPlayerCharacter(World, FVector(300, 400, 0));
	ATPSCharacterBase* Outside = PDCharacterTestUtils::SpawnPlayerCharacter(World, FVector(600, 0, 0));
	ATPSCharacterBase* BehindWall = PDCharacterTestUtils::SpawnPlayerCharacter(World, FVector(0, -300, 0));
	AStaticMeshActor* Wall = World->SpawnActor<AStaticMeshActor>(FVector(0, -150, 0), FRotator::ZeroRotator);
	APDActionProjectile* Projectile = World->SpawnActor<APDActionProjectile>(FVector::ZeroVector, FRotator::ZeroRotator);
	if (!TestTrue(TEXT("대상·벽·투사체를 만든다."), Thrower && Near && Middle && Edge && Outside && BehindWall && Wall && Projectile))
	{
		PDTestWorldUtils::DestroyTestWorld(World);
		return false;
	}
	Wall->GetStaticMeshComponent()->SetMobility(EComponentMobility::Movable);
	Wall->GetStaticMeshComponent()->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));
	Wall->GetStaticMeshComponent()->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
	Wall->SetActorScale3D(FVector(3.0f, 0.2f, 4.0f));

	UPDApplyGameplayEffectFragment* Damage = NewObject<UPDApplyGameplayEffectFragment>(Projectile);
	Damage->EffectRecipe.EffectClass = UPDGE_Damage::StaticClass();
	FPDSetByCallerValueStruct& Value = Damage->EffectRecipe.SetByCallers.AddDefaulted_GetRef();
	Value.DataTag = TAG_PD_Data_Damage;
	Value.Magnitude = 40.0f;
	FPDProjectileLaunchConfigStruct Launch;
	Launch.ProjectileClass = APDActionProjectile::StaticClass();
	Launch.ProjectileMesh = NewObject<UStaticMesh>(Projectile);
	FPDProjectileExplosionConfigStruct Explosion;
	Explosion.ExplosionRadius = 500.0f;
	Explosion.FullDamageRadius = 150.0f;
	Explosion.EdgeDamageScale = 0.25f;
	Explosion.bAffectInstigator = true;
	Explosion.bRequireLineOfSight = true;

	bool bNearExplosion = false;
	const UPDHealthAttributeSet* NearHealth = Near->GetPDAbilitySystemComponent()->GetSet<UPDHealthAttributeSet>();
	const FDelegateHandle Bound = NearHealth->OnDamaged.AddLambda([&bNearExplosion](const FPDDamageEvent& Event)
	{
		bNearExplosion = Event.IsExplosion();
	});
	UPDAbilitySystemComponent* ThrowerAbilitySystem = Thrower->GetPDAbilitySystemComponent();
	TestTrue(TEXT("던진 사람을 Instigator로 투사체를 준비한다."), Projectile->InitializeProjectile(
		Launch, Explosion, { Damage }, {}, ThrowerAbilitySystem, Thrower, Thrower, Thrower, FVector::ZeroVector, 1.0f));
	TestTrue(TEXT("투사체를 폭발시킨다."), Projectile->Detonate());
	NearHealth->OnDamaged.Remove(Bound);

	TestEqual(TEXT("1.5m 안은 피해 그대로다."), Health(Near), 60.0f, 0.01f);
	TestEqual(TEXT("3.25m는 40의 62.5%다."), Health(Middle), 75.0f, 0.01f);
	TestEqual(TEXT("5m 경계는 40의 25%다."), Health(Edge), 90.0f, 0.01f);
	TestEqual(TEXT("반경 밖은 맞지 않는다."), Health(Outside), 100.0f, 0.01f);
	TestEqual(TEXT("벽 뒤는 맞지 않는다."), Health(BehindWall), 100.0f, 0.01f);
	TestEqual(TEXT("던진 사람도 맞는다."), Health(Thrower), 60.0f, 0.01f);
	TestTrue(TEXT("피해 결과가 폭발로 표시된다."), bNearExplosion);
	PDTestWorldUtils::DestroyTestWorld(World);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDProjectileMeshSpinTest,
	"PADO.Item.Grenade.MeshSpin",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDProjectileMeshSpinTest::RunTest(const FString& Parameters)
{
	FWorldContext* WorldContext = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(WorldContext);
	ATPSCharacterBase* Thrower = World ? PDCharacterTestUtils::SpawnPlayerCharacter(World, FVector(-300, 0, 0)) : nullptr;
	APDActionProjectile* Spinning = World ? World->SpawnActor<APDActionProjectile>(FVector::ZeroVector, FRotator::ZeroRotator) : nullptr;
	APDActionProjectile* Facing = World ? World->SpawnActor<APDActionProjectile>(FVector(0, 300, 0), FRotator::ZeroRotator) : nullptr;
	if (!TestTrue(TEXT("던진 사람과 투사체를 만든다."), Thrower && Spinning && Facing))
	{
		PDTestWorldUtils::DestroyTestWorld(World);
		return false;
	}
	FPDProjectileLaunchConfigStruct Launch;
	Launch.ProjectileClass = APDActionProjectile::StaticClass();
	Launch.ProjectileMesh = NewObject<UStaticMesh>(Spinning);
	Launch.CollisionRadius = 5.0f;
	FPDProjectileExplosionConfigStruct Explosion;
	UPDAbilitySystemComponent* AbilitySystem = Thrower->GetPDAbilitySystemComponent();
	TestTrue(TEXT("기본 투사체를 준비한다."), Facing->InitializeProjectile(
		Launch, Explosion, {}, {}, AbilitySystem, Thrower, Thrower, Thrower, FVector::ZeroVector, 1.0f));
	TestFalse(TEXT("기본 투사체는 틱하지 않는다."), Facing->IsActorTickEnabled());
	TestTrue(TEXT("기본 투사체는 진행 방향을 바라본다."), Facing->GetProjectileMovement()->bRotationFollowsVelocity);

	Launch.bSpinMesh = true;
	Launch.MaxSpinSpeed = 1080.0f;
	TestTrue(TEXT("구르는 투사체를 준비한다."), Spinning->InitializeProjectile(
		Launch, Explosion, {}, {}, AbilitySystem, Thrower, Thrower, Thrower, FVector::ZeroVector, 1.0f));
	TestTrue(TEXT("구르는 투사체는 틱한다."), Spinning->IsActorTickEnabled());
	TestFalse(TEXT("진행 방향 바라보기를 끈다."), Spinning->GetProjectileMovement()->bRotationFollowsVelocity);
	TestFalse(TEXT("회전 보간을 끈다(보간이 메시 회전을 덮지 않게)."), Spinning->GetProjectileMovement()->bInterpRotation);

	const UStaticMeshComponent* Mesh = Spinning->FindComponentByClass<UStaticMeshComponent>();
	AActor* SpinningActor = Spinning;
	SpinningActor->Tick(0.1f);
	const FQuat Start = Mesh->GetComponentQuat();
	Spinning->SetActorLocation(FVector(1, 0, 0));
	SpinningActor->Tick(0.1f);
	TestEqual(TEXT("1cm를 굴러가면 1/5 라디안 돈다."), static_cast<float>(Start.AngularDistance(Mesh->GetComponentQuat())), 0.2f, 0.001f);

	const FQuat BeforeFast = Mesh->GetComponentQuat();
	Spinning->SetActorLocation(FVector(101, 0, 0));
	SpinningActor->Tick(0.01f);
	TestEqual(TEXT("빨리 움직여도 최대 회전 속도(1080도/초)를 넘지 않는다."),
		static_cast<float>(BeforeFast.AngularDistance(Mesh->GetComponentQuat())), FMath::DegreesToRadians(10.8f), 0.001f);

	const FQuat BeforeFall = Mesh->GetComponentQuat();
	Spinning->SetActorLocation(FVector(101, 0, -50));
	SpinningActor->Tick(0.1f);
	TestTrue(TEXT("수직으로만 움직이면 돌지 않는다."), BeforeFall.Equals(Mesh->GetComponentQuat(), 1e-4f));
	PDTestWorldUtils::DestroyTestWorld(World);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDExplosionNoiseInstigatorTest,
	"PADO.GAS.Fragment.Noise.ProjectileInstigator",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDExplosionNoiseInstigatorTest::RunTest(const FString& Parameters)
{
	FWorldContext* WorldContext = nullptr;
	UWorld* World = PDTestWorldUtils::CreateTestWorld(WorldContext);
	ATPSCharacterBase* Thrower = World ? PDCharacterTestUtils::SpawnPlayerCharacter(World, FVector(0, 0, 80)) : nullptr;
	TArray<FAINoiseEvent>* Events = World ? PDNoiseTests::GetNoiseEvents(*World) : nullptr;
	FActorSpawnParameters Params;
	Params.Instigator = Thrower;
	AActor* Projectile = World && Thrower ? World->SpawnActor<AActor>(AActor::StaticClass(), FTransform(FVector(400, 0, 0)), Params) : nullptr;
	if (!TestNotNull(TEXT("던진 사람을 만든다."), Thrower) || !TestNotNull(TEXT("엔진 청각 큐가 있다."), Events) ||
		!TestNotNull(TEXT("Instigator가 있는 투사체 대역을 만든다."), Projectile))
	{
		PDTestWorldUtils::DestroyTestWorld(World);
		return false;
	}
	USceneComponent* Root = NewObject<USceneComponent>(Projectile);
	Projectile->SetRootComponent(Root);
	Root->RegisterComponent();
	Projectile->SetActorLocation(FVector(400, 0, 0));

	UPDReportNoiseFragment* Noise = NewObject<UPDReportNoiseFragment>();
	Noise->NoiseTag = TEXT("Explosion");
	FPDActionExecutionContext Context;
	Context.SourceActor = Projectile;
	Context.SourceAbilitySystem = Thrower->GetAbilitySystemComponent();
	TestTrue(TEXT("투사체 위치에서 소음을 보고한다."), Noise->Execute(Context));
	if (TestEqual(TEXT("소음 하나다."), Events->Num(), 1))
	{
		TestTrue(TEXT("폭발 지점에서 난다."), Events->Last().NoiseLocation.Equals(FVector(400, 0, 0)));
		TestTrue(TEXT("발생자는 던진 사람이다."), Events->Last().Instigator == Thrower);
	}
	PDTestWorldUtils::DestroyTestWorld(World);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDGrenadeDefinitionTest,
	"PADO.Item.Grenade.Definition",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDGrenadeDefinitionTest::RunTest(const FString& Parameters)
{
	const UPDItemDefinition* Grenade = LoadObject<UPDItemDefinition>(nullptr,
		TEXT("/Game/PADO/Item/Definition/Consumable/DA_Item_Grenade.DA_Item_Grenade"));
	if (!TestNotNull(TEXT("수류탄 정의가 있다."), Grenade))
	{
		return false;
	}
	FString Error;
	TestTrue(TEXT("정의가 유효하다."), Grenade->Validate(Error));
	TestEqual(TEXT("Items.csv 수류탄 ID"), Grenade->ItemId.ToString(), FString(TEXT("Item.Id.Consumable.Grenade")));
	TestEqual(TEXT("한 칸 3개"), Grenade->MaxStackSize, 3);
	TestEqual(TEXT("무게 0.5"), Grenade->Weight, 0.5f, 0.001f);
	TestNotNull(TEXT("퀵슬롯에 등록한다."), Grenade->FindTrait<UPDItemQuickslotTrait>());
	TestEqual(TEXT("수류탄 메시"), GetNameSafe(Grenade->Presentation.StaticMesh), FString(TEXT("SM_Hand_Granate")));

	const UPDSingleActionDefinition* Action = Cast<UPDSingleActionDefinition>(Grenade->UseAction);
	const FPDActionHookStruct* Execute = Action ? Action->FindActionHook(TAG_PD_ActionHook_OnExecute) : nullptr;
	if (!TestNotNull(TEXT("Single Action의 실행 Hook이 있다."), Execute) ||
		!TestEqual(TEXT("소모와 투척 두 단계다."), Execute->Fragments.Num(), 2))
	{
		return false;
	}
	TestTrue(TEXT("먼저 1개를 소모한다(실패하면 던지지 않는다)."),
		Execute->Fragments[0]->IsA<UPDConsumeInventoryItemFragment>() && Execute->Fragments[0]->bRequired);
	const UPDThrowProjectileFragment* Throw = Cast<UPDThrowProjectileFragment>(Execute->Fragments[1]);
	if (!TestTrue(TEXT("그다음 던진다."), Throw && Throw->bRequired))
	{
		return false;
	}
	TestFalse(TEXT("투척 속도는 고정이다."), Throw->LaunchConfig.bEnableCharge);
	TestTrue(TEXT("총처럼 조준 중에만 던진다."), Action->bRequireAim);
	TestTrue(TEXT("움직인 만큼 구르며 돈다."), Throw->LaunchConfig.bSpinMesh);
	const FPDProjectileExplosionConfigStruct& Explosion = Throw->ExplosionConfig;
	TestTrue(TEXT("신관으로 터진다."), Explosion.DetonationMode == EPDProjectileDetonationMode::OnFuse);
	TestEqual(TEXT("신관 3초"), Explosion.FuseDuration, 3.0f, 0.001f);
	TestEqual(TEXT("반경 5m"), Explosion.ExplosionRadius, 500.0f, 0.01f);
	TestEqual(TEXT("전량 1.5m"), Explosion.FullDamageRadius, 150.0f, 0.01f);
	TestEqual(TEXT("가장자리 30/120"), Explosion.EdgeDamageScale, 0.25f, 0.001f);
	TestTrue(TEXT("본인 포함"), Explosion.bAffectInstigator);
	TestTrue(TEXT("벽 가림 검사"), Explosion.bRequireLineOfSight);
	TestEqual(TEXT("대상 제한 없음"), Explosion.MaximumTargets, 0);
	const UPDApplyGameplayEffectFragment* Damage = Throw->ExplosionTargetFragments.Num() == 1
		? Cast<UPDApplyGameplayEffectFragment>(Throw->ExplosionTargetFragments[0]) : nullptr;
	if (TestNotNull(TEXT("폭발 대상에게 피해를 준다."), Damage))
	{
		const FPDSetByCallerValueStruct* Center = Damage->EffectRecipe.SetByCallers.FindByPredicate(
			[](const FPDSetByCallerValueStruct& Value) { return Value.DataTag == TAG_PD_Data_Damage; });
		TestEqual(TEXT("중심 피해 120"), Center ? Center->Magnitude : 0.0f, 120.0f, 0.01f);
	}
	bool bCue = false;
	bool bNoise = false;
	for (const UPDActionFragment* Fragment : Throw->ExplosionPresentationFragments)
	{
		if (const UPDExecuteGameplayCueFragment* Cue = Cast<UPDExecuteGameplayCueFragment>(Fragment))
		{
			bCue |= Cue->CueTag.ToString() == TEXT("GameplayCue.Weapon.Grenade.Explosion");
		}
		if (const UPDReportNoiseFragment* Noise = Cast<UPDReportNoiseFragment>(Fragment))
		{
			bNoise |= Noise->NoiseTag == FName(TEXT("Explosion")) && Noise->ApplicationScope == EPDActionScope::Source;
		}
	}
	TestTrue(TEXT("폭발 연출 Cue를 낸다."), bCue);
	TestTrue(TEXT("폭발 지점에서 AI 소음을 낸다."), bNoise);
	return true;
}

#endif
