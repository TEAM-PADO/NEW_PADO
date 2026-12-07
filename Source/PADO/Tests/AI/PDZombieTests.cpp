#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "AbilitySystemComponent.h"
#include "GameplayEffect.h"
#include "AI/Components/PDAITargetSensingComponent.h"
#include "AI/Zombie/PDZombie.h"
#include "AI/Zombie/PDZombieStatsData.h"
#include "AI/Zombie/PDZombieController.h"
#include "AI/Zombie/PDZombieProjectile.h"
#include "AI/Zombie/Animation/PDZombieAnimInstance.h"
#include "AI/Zombie/PDZombieSubsystem.h"
#include "AI/Noise/PDNoiseMessage.h"
#include "AI/Zombie/Dispatch/PDZombieDispatchPoint.h"
#include "AI/Zombie/Dispatch/PDZombieDispatchSubsystem.h"
#include "AI/Zombie/PDZombieBalanceData.h"
#include "AI/Zombie/Noise/PDZombieNoiseSubsystem.h"
#include "AI/Zombie/Noise/PDZombieNoiseZone.h"
#include "AI/Zombie/Noise/PDZombieSpawnPoint.h"
#include "EngineUtils.h"
#include "AbilitySystem/Attribute/PDCombatAttributeSet.h"
#include "AbilitySystem/Attribute/PDHealthAttributeSet.h"
#include "AbilitySystem/Component/PDAbilitySystemComponent.h"
#include "AbilitySystem/Effect/PDGE_Damage.h"
#include "Character/PDHealthComponent.h"
#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "Tests/PDCharacterTestUtils.h"
#include "Tests/PDTestWorldUtils.h"
#include "Core/Raid/PDRaidGameState.h"

namespace PDZombieTests
{
	struct FWorldScope
	{
		FWorldContext* Context = nullptr;
		UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(Context);
		~FWorldScope() { PDTestWorldUtils::DestroyTestWorld(World); }
	};

	/** 자동 빙의 없이 좀비를 만들고 BeginPlay까지 진행한다. 체력·원래 자리가 이때 정해진다. MaxHealth가 0보다 크면 기본값 대신 쓴다. */
	APDZombie* SpawnZombie(UWorld& World, const FVector& Location, const float MaxHealth = 0.0f)
	{
		const FTransform Transform(FRotator::ZeroRotator, Location);
		APDZombie* Zombie = World.SpawnActorDeferred<APDZombie>(APDZombie::StaticClass(), Transform, nullptr, nullptr,
			ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
		if (!Zombie) return nullptr;
		Zombie->AutoPossessAI = EAutoPossessAI::Disabled;
		if (MaxHealth > 0.0f)
		{
			// 종류별 수치 에셋을 하나 만들어 체력만 바꾼다(좀비가 참조해 GC에서 지켜진다).
			UPDZombieStatsData* Stats = NewObject<UPDZombieStatsData>(Zombie);
			Stats->MaxHealth = MaxHealth;
			FindFProperty<FObjectProperty>(APDZombie::StaticClass(), TEXT("Stats"))->SetObjectPropertyValue_InContainer(Zombie, Stats);
		}
		Zombie->FinishSpawning(Transform);
		Zombie->DispatchBeginPlay();
		return Zombie;
	}

	/** 실제 게임처럼 PlayerController가 조종하는 플레이어 몸. 좀비의 타격 후보는 PlayerController의 Pawn이다. */
	ATPSCharacterBase* SpawnPlayer(UWorld& World, const FVector& Location)
	{
		APlayerController* Controller = World.SpawnActor<APlayerController>();
		ATPSCharacterBase* Body = PDCharacterTestUtils::SpawnPlayerCharacter(&World, Location);
		if (!Controller || !Body || !Body->GetPlayerState()) return nullptr;
		Controller->PlayerState = Body->GetPlayerState();
		Controller->PlayerState->SetOwner(Controller);
		Controller->Possess(Body);
		return Body;
	}

	float GetHealth(const APawn& Body)
	{
		const UAbilitySystemComponent* ASC = Body.GetPlayerState()
			? Body.GetPlayerState()->FindComponentByClass<UAbilitySystemComponent>() : nullptr;
		return ASC ? ASC->GetNumericAttribute(UPDHealthAttributeSet::GetHealthAttribute()) : -1.0f;
	}

	/** 디자이너가 DA_ZombieBalance 값을 바꿔도 테스트는 코드 기본값(필요하면 테스트가 정한 값)으로 검증한다. */
	struct FBalanceScope
	{
		UPDZombieBalanceData* Data = NewObject<UPDZombieBalanceData>(GetTransientPackage());
		FBalanceScope() { Data->AddToRoot(); UPDZombieBalanceData::SetOverride(Data); }
		~FBalanceScope() { UPDZombieBalanceData::SetOverride(nullptr); Data->RemoveFromRoot(); }
	};

	/** 좀비 정면(+X)에서 캡슐 표면 사이가 Gap인 위치. */
	FVector InFront(const APDZombie& Zombie, const APawn& Body, const float Gap)
	{
		const float Radii = Zombie.GetCapsuleComponent()->GetScaledCapsuleRadius() + Body.GetSimpleCollisionRadius();
		return Zombie.GetActorLocation() + FVector(Radii + Gap, 0.0f, 0.0f);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDZombieAttackTest,
	"PADO.AI.Zombie.Attack",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDZombieAttackTest::RunTest(const FString& Parameters)
{
	using namespace PDZombieTests;
	FWorldScope Scope;
	if (!TestNotNull(TEXT("테스트 World"), Scope.World)) return false;
	UWorld& World = *Scope.World;

	APDZombie* Zombie = SpawnZombie(World, FVector(0.0f, 0.0f, 100.0f), 70.0f);
	TestTrue(TEXT("애니메이션 갱신 빈도 자동 조절"), Zombie->GetMesh()->bEnableUpdateRateOptimizations);
	// 소리를 내는 기기는 듣는 위치에서 가까운 화면 밖 좀비만 자세까지 갱신한다(Balance 테스트). 듣는 위치가 없으면 먼 것으로 본다.
	TestTrue(TEXT("듣는 위치가 없으면 화면 밖은 몽타주만 갱신"),
		Zombie->GetMesh()->VisibilityBasedAnimTickOption == EVisibilityBasedAnimTickOption::OnlyTickMontagesWhenNotRendered);
	TestTrue(TEXT("전용 서버 기본값은 몽타주만 갱신"),
		GetDefault<APDZombie>()->GetMesh()->VisibilityBasedAnimTickOption == EVisibilityBasedAnimTickOption::OnlyTickMontagesWhenNotRendered);
	TestEqual(TEXT("복제 빈도를 낮춤"), Zombie->GetNetUpdateFrequency(), 30.0f);
	ATPSCharacterBase* Target = SpawnPlayer(World, FVector(1000.0f, 0.0f, 100.0f));
	ATPSCharacterBase* Behind = SpawnPlayer(World, FVector(-1000.0f, 0.0f, 100.0f));
	if (!TestNotNull(TEXT("좀비"), Zombie) || !TestNotNull(TEXT("정면 플레이어"), Target) || !TestNotNull(TEXT("뒤쪽 플레이어"), Behind))
	{
		return false;
	}
	const UAbilitySystemComponent* ZombieASC = Zombie->GetAbilitySystemComponent();
	TestEqual(TEXT("지정한 최대 체력을 적용"),
		ZombieASC ? ZombieASC->GetNumericAttribute(UPDHealthAttributeSet::GetHealthAttribute()) : -1.0f, 70.0f);
	TestEqual(TEXT("BeginPlay 위치를 원래 자리로 기억"), Zombie->GetHomeLocation(), FVector(0.0f, 0.0f, 100.0f));

	// 휘두르는 순간이 준비 끝에 오도록 몽타주 시작 지점·속도를 고른다.
	float StartSeconds = -1.0f;
	float PlayRate = -1.0f;
	FPDZombieAttackAnim Anim;
	Zombie->GetAttackMontageTiming(Anim, StartSeconds, PlayRate);
	TestTrue(TEXT("휘두름 시각이 없으면 처음부터 원래 속도"), StartSeconds == 0.0f && PlayRate == 1.0f);
	Anim.StrikeSeconds = Zombie->GetStats().WindupSeconds + 0.5f;
	Zombie->GetAttackMontageTiming(Anim, StartSeconds, PlayRate);
	TestEqual(TEXT("휘두름이 늦으면 앞부분을 건너뜀"), StartSeconds, 0.5f);
	TestEqual(TEXT("앞부분을 건너뛰면 원래 속도"), PlayRate, 1.0f);
	Anim.StrikeSeconds = Zombie->GetStats().WindupSeconds * 0.5f;
	Zombie->GetAttackMontageTiming(Anim, StartSeconds, PlayRate);
	TestEqual(TEXT("휘두름이 이르면 처음부터"), StartSeconds, 0.0f);
	TestEqual(TEXT("휘두름이 이르면 느리게 재생"), PlayRate, 0.5f);

	// 공격 동작은 무작위로 고르되 직전 동작은 반복하지 않는다. 하나뿐이거나 없으면 0번.
	TestEqual(TEXT("동작이 없으면 0번"), Zombie->PickAttackAnimIndex(Zombie->AttackAnims.Num()), 0);
	TestNull(TEXT("동작이 없으면 재생할 동작 없음"), Zombie->GetCurrentAttackAnim());
	Zombie->AttackAnims.SetNum(4);
	int32 PreviousIndex = Zombie->PickAttackAnimIndex(Zombie->AttackAnims.Num());
	bool bInRange = Zombie->AttackAnims.IsValidIndex(PreviousIndex);
	bool bNoRepeat = true;
	TSet<int32> Seen{PreviousIndex};
	for (int32 Index = 0; Index < 60; ++Index)
	{
		const int32 Next = Zombie->PickAttackAnimIndex(Zombie->AttackAnims.Num());
		bInRange &= Zombie->AttackAnims.IsValidIndex(Next);
		bNoRepeat &= Next != PreviousIndex;
		Seen.Add(Next);
		PreviousIndex = Next;
	}
	TestTrue(TEXT("고른 동작은 목록 안"), bInRange);
	TestTrue(TEXT("직전 동작은 반복하지 않음"), bNoRepeat);
	TestEqual(TEXT("모든 동작이 나옴"), Seen.Num(), 4);
	Zombie->AttackAnims.SetNum(1);
	TestEqual(TEXT("하나뿐이면 0번"), Zombie->PickAttackAnimIndex(Zombie->AttackAnims.Num()), 0);
	Zombie->AttackAnims.Reset();

	TestFalse(TEXT("사거리 밖 표적에게는 공격을 시작하지 않음"), Zombie->CanStartAttack(Target));
	Target->SetActorLocation(InFront(*Zombie, *Target, 50.0f));
	Behind->SetActorLocation(Zombie->GetActorLocation() - FVector(80.0f, 0.0f, 0.0f));
	TestTrue(TEXT("사거리 안 활동 가능 플레이어에게 공격 가능"), Zombie->CanStartAttack(Target));

	// 다가오는 중이면 준비 동작 동안 공격 이동 속도로 걸어갈 거리만큼 더 먼 곳에서 시작한다.
	UCharacterMovementComponent* Movement = Zombie->GetCharacterMovement();
	Zombie->SetMovementPace(true);
	const float ChaseMaxSpeed = Movement->MaxWalkSpeed;
	const float WindupLead = ChaseMaxSpeed * Zombie->GetStats().AttackMoveSpeedScale * Zombie->GetStats().WindupSeconds;
	Target->SetActorLocation(InFront(*Zombie, *Target, Zombie->GetStats().AttackStartRange + WindupLead * 0.5f));
	TestFalse(TEXT("서 있으면 늘어나지 않은 시작 거리 밖"), Zombie->CanStartAttack(Target));
	Movement->Velocity = FVector(Zombie->GetStats().ChaseSpeed, 0.0f, 0.0f);
	TestTrue(TEXT("다가오는 중이면 준비 동안 걸어갈 거리만큼 일찍 시작"), Zombie->CanStartAttack(Target));
	Movement->Velocity = FVector(-Zombie->GetStats().ChaseSpeed, 0.0f, 0.0f);
	TestFalse(TEXT("멀어지는 중에는 늘지 않음"), Zombie->CanStartAttack(Target));
	Movement->Velocity = FVector(Zombie->GetStats().ChaseSpeed * 2.0f, 0.0f, 0.0f);
	Target->SetActorLocation(InFront(*Zombie, *Target, Zombie->GetStats().AttackStartRange + WindupLead + 20.0f));
	TestFalse(TEXT("빨라도 공격 이동 속도로 걸어갈 거리까지만 늘어남"), Zombie->CanStartAttack(Target));
	// 표적이 기본 이동으로 멀어지면 줄어드는 거리만큼만 일찍 시작한다(멀리서 헛휘두르지 않음).
	TestTrue(TEXT("공격 이동 속도가 플레이어 기본 이동(350)보다 빠름"), ChaseMaxSpeed * Zombie->GetStats().AttackMoveSpeedScale > 350.0f);
	Movement->Velocity = FVector(Zombie->GetStats().ChaseSpeed, 0.0f, 0.0f);
	Target->GetCharacterMovement()->Velocity = FVector(ChaseMaxSpeed * Zombie->GetStats().AttackMoveSpeedScale, 0.0f, 0.0f);
	Target->SetActorLocation(InFront(*Zombie, *Target, Zombie->GetStats().AttackStartRange + 20.0f));
	TestFalse(TEXT("같은 속도로 도망치는 표적에게는 시작 거리가 늘지 않음"), Zombie->CanStartAttack(Target));
	Target->GetCharacterMovement()->Velocity = FVector(-500.0f, 0.0f, 0.0f);
	Target->SetActorLocation(InFront(*Zombie, *Target, Zombie->GetStats().AttackStartRange + WindupLead + 20.0f));
	TestFalse(TEXT("다가오는 표적은 서 있는 것으로 봄"), Zombie->CanStartAttack(Target));
	Target->GetCharacterMovement()->Velocity = FVector::ZeroVector;
	Movement->Velocity = FVector::ZeroVector;
	Target->SetActorLocation(InFront(*Zombie, *Target, 50.0f));

	// 준비 동안 표적 쪽으로 천천히 돌며 따라 걷고, 타격 순간 바라보는 방향으로 판정한다.
	const float MoveBraking = Movement->BrakingDecelerationWalking;
	TestTrue(TEXT("공격 시작"), Zombie->StartAttack(Target));
	TestEqual(TEXT("준비 단계"), Zombie->GetAttackState().Phase, EPDZombieAttackPhase::Windup);
	TestTrue(TEXT("공격 중에만 좀비 액터 틱(몸 회전) 켬"), Zombie->IsActorTickEnabled());
	TestEqual(TEXT("공격 중에는 공격 감속 사용"), Movement->BrakingDecelerationWalking, Zombie->GetStats().AttackBrakingDeceleration);
	TestEqual(TEXT("준비 동안 공격 이동 속도로 따라 걸음"), Movement->MaxWalkSpeed, ChaseMaxSpeed * Zombie->GetStats().AttackMoveSpeedScale);
	TestFalse(TEXT("공격 중에는 몸 방향을 이동 방향에 맡기지 않음"), Movement->bOrientRotationToMovement);
	Zombie->SetMovementPace(true);
	TestEqual(TEXT("공격 중 판단 갱신에도 공격 이동 속도 유지"), Movement->MaxWalkSpeed, ChaseMaxSpeed * Zombie->GetStats().AttackMoveSpeedScale);
	TestTrue(TEXT("시작 방향은 표적 방향"), Zombie->GetAttackState().LockedDirection.Equals(FVector::ForwardVector, 0.01f));
	TestFalse(TEXT("공격 중에는 새 공격 불가"), Zombie->CanStartAttack(Target));
	// 바로 옆으로 빠지면 몸이 회전 속도만큼만 따라 돈다.
	Target->SetActorLocation(Zombie->GetActorLocation() + FVector(0.0f, 150.0f, 0.0f));
	Zombie->Tick(0.1f);
	TestEqual(TEXT("표적 쪽으로 회전 속도만큼만 돎"), static_cast<float>(Zombie->GetActorRotation().Yaw), Zombie->GetStats().AttackTurnRateDegrees * 0.1f, 0.5f);
	PDTestWorldUtils::AdvanceTimers(World, Zombie->GetStats().WindupSeconds + 0.01f);
	TestEqual(TEXT("옆으로 피하면 피해 없음"), GetHealth(*Target), 100.0f);
	TestEqual(TEXT("판정 방향 뒤쪽은 피해 없음"), GetHealth(*Behind), 100.0f);
	TestTrue(TEXT("판정 방향은 타격 순간 바라본 방향"),
		Zombie->GetAttackState().LockedDirection.Equals(Zombie->GetActorForwardVector().GetSafeNormal2D(), 0.01f));
	TestEqual(TEXT("타격 뒤 후딜"), Zombie->GetAttackState().Phase, EPDZombieAttackPhase::Recovery);
	PDTestWorldUtils::AdvanceTimers(World, Zombie->GetStats().RecoverySeconds + 0.01f);
	TestFalse(TEXT("후딜이 끝나면 공격 종료"), Zombie->IsAttacking());
	TestFalse(TEXT("공격이 끝나면 좀비 액터 틱 끔"), Zombie->IsActorTickEnabled());
	TestEqual(TEXT("공격이 끝나면 이동 감속 복구"), Movement->BrakingDecelerationWalking, MoveBraking);
	TestEqual(TEXT("공격이 끝나면 이동 속도 복구"), Movement->MaxWalkSpeed, ChaseMaxSpeed);
	TestTrue(TEXT("공격이 끝나면 이동 방향 회전 복구"), Movement->bOrientRotationToMovement);
	Zombie->SetActorRotation(FRotator::ZeroRotator);

	// 정면에 남아 있으면 타격 한 번에 한 번만 맞는다.
	Target->SetActorLocation(InFront(*Zombie, *Target, 50.0f));
	TestTrue(TEXT("다시 공격 시작"), Zombie->StartAttack(Target));
	PDTestWorldUtils::AdvanceTimers(World, Zombie->GetStats().WindupSeconds + 0.01f);
	TestEqual(TEXT("정면 대상은 한 번 피해"), GetHealth(*Target), 100.0f - Zombie->GetStats().AttackDamage);
	TestEqual(TEXT("뒤쪽 대상은 계속 피해 없음"), GetHealth(*Behind), 100.0f);
	PDTestWorldUtils::AdvanceTimers(World, Zombie->GetStats().RecoverySeconds + 0.01f);
	TestEqual(TEXT("후딜 동안 추가 피해 없음"), GetHealth(*Target), 100.0f - Zombie->GetStats().AttackDamage);

	// 관통력 2: 조끼 3등급 대상은 피해가 절반(2등급 이하는 그대로).
	UAbilitySystemComponent* BehindASC = Behind->GetPlayerState() ? Behind->GetPlayerState()->FindComponentByClass<UAbilitySystemComponent>() : nullptr;
	if (TestNotNull(TEXT("뒤쪽 플레이어 ASC"), BehindASC))
	{
		TestEqual(TEXT("좀비 공격 관통력 기본 2"), Zombie->GetStats().AttackPenetration, 2.0f);
		BehindASC->SetNumericAttributeBase(UPDCombatAttributeSet::GetBodyArmorGradeAttribute(), 3.0f);
		const FVector TargetSpot = Target->GetActorLocation();
		const FVector BehindSpot = Behind->GetActorLocation();
		Target->SetActorLocation(TargetSpot + FVector(0.0f, 3000.0f, 0.0f));
		Behind->SetActorLocation(InFront(*Zombie, *Behind, 50.0f));
		TestTrue(TEXT("조끼 3등급 대상 공격 시작"), Zombie->StartAttack(Behind));
		PDTestWorldUtils::AdvanceTimers(World, Zombie->GetStats().WindupSeconds + 0.01f);
		TestEqual(TEXT("조끼 3등급은 피해 절반"), GetHealth(*Behind), 100.0f - Zombie->GetStats().AttackDamage * 0.5f);
		PDTestWorldUtils::AdvanceTimers(World, Zombie->GetStats().RecoverySeconds + 0.01f);
		Behind->SetActorLocation(BehindSpot);
		Target->SetActorLocation(TargetSpot);
	}

	// 맞을 때마다 피격 반응 순번이 오르고, 공격자에게서 멀어지는 방향을 기록한다(애니메이션 튕김·사망 방향).
	const uint8 HitSequence = Zombie->GetHitReaction().Sequence;
	const FGameplayEffectSpec DamageSpec;
	FPDDamageEvent Damage(DamageSpec);
	Damage.Instigator = Target;
	Damage.Damage = 5.0f;
	Damage.OldHealth = 70.0f;
	Damage.NewHealth = 65.0f;
	Zombie->HandleDamaged(Damage);
	TestEqual(TEXT("피격마다 순번 증가"), Zombie->GetHitReaction().Sequence, static_cast<uint8>(HitSequence + 1));
	const FVector Away = (Zombie->GetActorLocation() - Target->GetActorLocation()).GetSafeNormal2D();
	TestTrue(TEXT("공격자에게서 멀어지는 방향"), FVector(Zombie->GetHitReaction().Direction).Equals(Away, 0.02f));

	// 배회 출발 전 제자리 돌기: 회전 속도만큼만 돌고, 다 돌면 완료.
	Zombie->SetActorRotation(FRotator::ZeroRotator);
	TestEqual(TEXT("옆 방향까지 90도"), Zombie->GetYawDeltaTo(FVector::RightVector), 90.0f, 0.1f);
	TestFalse(TEXT("한 번에 다 돌지 않음"), Zombie->TurnInPlaceStep(FVector::RightVector, 0.1f));
	TestEqual(TEXT("회전 속도만큼 돎"), Zombie->GetYawDeltaTo(FVector::RightVector),
		90.0f - Zombie->GetStats().TurnInPlaceDegreesPerSecond * 0.1f, 0.5f);
	bool bTurned = false;
	for (int32 Index = 0; Index < 20 && !bTurned; ++Index) bTurned = Zombie->TurnInPlaceStep(FVector::RightVector, 0.1f);
	TestTrue(TEXT("다 돌면 완료"), bTurned && Zombie->GetYawDeltaTo(FVector::RightVector) < 3.0f);
	Zombie->SetActorRotation(FRotator::ZeroRotator);

	// 공격마다 반반 확률로 좌우 반전(오른손 공격). 여러 번 시작하면 둘 다 나온다.
	bool bSawMirrored = false;
	bool bSawNormal = false;
	for (int32 Index = 0; Index < 40 && Zombie->StartAttack(Target); ++Index)
	{
		(Zombie->GetAttackState().bMirrored ? bSawMirrored : bSawNormal) = true;
		Zombie->CancelAttack();
	}
	TestTrue(TEXT("반전·원래 공격이 모두 나옴"), bSawMirrored && bSawNormal);

	// 준비 중 사망하면 예약 타격이 남지 않는다.
	TestTrue(TEXT("세 번째 공격 시작"), Zombie->StartAttack(Target));
	Zombie->GetHealthComponent()->Kill(nullptr, nullptr);
	TestFalse(TEXT("사망하면 공격 정리"), Zombie->IsAttacking());
	TestEqual(TEXT("공격이 끊겨도 이동 감속 복구"), Zombie->GetCharacterMovement()->BrakingDecelerationWalking, MoveBraking);
	PDTestWorldUtils::AdvanceTimers(World, Zombie->GetStats().WindupSeconds + 0.01f);
	TestEqual(TEXT("사망 후 늦은 피해 없음"), GetHealth(*Target), 100.0f - Zombie->GetStats().AttackDamage);
	TestFalse(TEXT("죽은 좀비는 공격 불가"), Zombie->CanStartAttack(Target));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDZombieDecisionTest,
	"PADO.AI.Zombie.Decision",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDZombieDecisionTest::RunTest(const FString& Parameters)
{
	using namespace PDZombieTests;
	FBalanceScope Balance;
	FWorldScope Scope;
	if (!TestNotNull(TEXT("테스트 World"), Scope.World)) return false;
	UWorld& World = *Scope.World;

	const FVector Home(0.0f, 0.0f, 100.0f);
	APDZombie* Zombie = SpawnZombie(World, Home);
	// 시야 거리 밖에 둬 RefreshDecision의 시야 수집이 표적을 만들지 않게 한다.
	ATPSCharacterBase* Player = SpawnPlayer(World, FVector(5000.0f, 0.0f, 100.0f));
	APDZombieController* AI = World.SpawnActor<APDZombieController>();
	if (!TestNotNull(TEXT("좀비"), Zombie) || !TestNotNull(TEXT("플레이어"), Player) || !TestNotNull(TEXT("좀비 AI"), AI))
	{
		return false;
	}
	// C++ 컨트롤러에는 StateTree가 없다(BP 컨트롤러에서 지정). 판단 정보만 검증한다.
	AI->Possess(Zombie);
	int32 Changes = 0;
	AI->OnDecisionChanged.AddLambda([&Changes]() { ++Changes; });
	AI->RefreshDecision();
	TestFalse(TEXT("단서가 없으면 판단 정보 없음"),
		AI->CanAttack() || AI->IsTargetVisible() || AI->HasNoise() || AI->HasLastSeen() || AI->ShouldReturnHome());
	TestEqual(TEXT("바뀌지 않으면 발신하지 않음"), Changes, 0);
	TestFalse(TEXT("단서가 없으면 바라볼 대상 없음"), Zombie->GetLookTarget().bActive);

	AI->TargetSensing->RememberNoise(FVector(600.0f, 0.0f, 100.0f));
	AI->NoiseTime = 1.0f;
	AI->RefreshDecision();
	TestTrue(TEXT("소리만 들으면 조사 단서"), AI->HasNoise());
	FVector LookAt;
	TestTrue(TEXT("소리를 조사하면 소리 위치를 바라봄"),
		Zombie->GetLookAtLocation(LookAt) && LookAt.Equals(FVector(600.0f, 0.0f, 100.0f), 1.0f));
	AI->SetSearchMovement(APDZombieController::ESearchMovement::Sweep);
	TestFalse(TEXT("주변을 돌아볼 때는 한 점에 고개를 고정하지 않음"), Zombie->GetLookTarget().bActive);
	AI->SetSearchMovement(APDZombieController::ESearchMovement::None);
	TestTrue(TEXT("돌아보기가 끝나면 다시 소리 위치를 바라봄"), Zombie->GetLookTarget().bActive);
	TestEqual(TEXT("판단 정보가 바뀌면 발신"), Changes, 1);
	TestFalse(TEXT("소리만 들으면 목소리는 가라앉은 상태"), Zombie->IsVoiceAgitated());
	AI->TargetSensing->RememberVisibleTarget(*Player);
	AI->TargetSensing->MarkTargetLost();
	AI->LostSightTime = 2.0f;
	AI->RefreshDecision();
	TestTrue(TEXT("더 최근에 놓친 표적은 수색 단서"), AI->HasLastSeen());
	TestFalse(TEXT("오래된 소리는 보류"), AI->HasNoise());
	TestTrue(TEXT("놓친 표적을 수색하는 동안 흥분 목소리 유지"), Zombie->IsVoiceAgitated());
	AI->NoiseTime = 3.0f;
	AI->RefreshDecision();
	TestTrue(TEXT("더 최근에 들린 소리는 조사 단서"), AI->HasNoise());
	TestFalse(TEXT("오래된 목격 위치는 보류"), AI->HasLastSeen());
	TestTrue(TEXT("수색을 미루고 소리를 조사해도 흥분 유지"), Zombie->IsVoiceAgitated());

	AI->FinishInvestigation();
	TestFalse(TEXT("조사를 마치면 소리 단서 제거"), AI->HasNoise());
	TestTrue(TEXT("보류한 목격 위치가 다시 수색 단서"), AI->HasLastSeen());

	using ESearchMovement = APDZombieController::ESearchMovement;
	const UCharacterMovementComponent* Movement = Zombie->GetCharacterMovement();
	const float WalkSpeed = Movement->MaxWalkSpeed;
	AI->SetSearchMovement(ESearchMovement::Approach);
	const float ChaseSpeed = Movement->MaxWalkSpeed;
	AI->SetSearchMovement(ESearchMovement::Sweep);
	const float SearchSpeed = Movement->MaxWalkSpeed;
	TestTrue(TEXT("현장 수색은 보행보다 빠르고 추적보다 느림"), WalkSpeed < SearchSpeed && SearchSpeed < ChaseSpeed);
	AI->RefreshDecision();
	TestEqual(TEXT("판단 갱신 뒤에도 수색 속도 유지"), Movement->MaxWalkSpeed, SearchSpeed);
	AI->SetSearchMovement(ESearchMovement::None);
	TestEqual(TEXT("수색이 중단되면 보행 속도로 복귀"), Movement->MaxWalkSpeed, WalkSpeed);
	AI->SetSearchMovement(ESearchMovement::Sweep);
	AI->FinishSearch();
	TestEqual(TEXT("수색이 끝나면 보행 속도로 복귀"), Movement->MaxWalkSpeed, WalkSpeed);
	TestFalse(TEXT("수색을 마치면 목격 단서 제거"), AI->HasLastSeen());
	TestFalse(TEXT("수색을 마치면 목소리가 가라앉음"), Zombie->IsVoiceAgitated());
	TestFalse(TEXT("원래 자리에서는 복귀 불필요"), AI->ShouldReturnHome());

	// 소리를 들으면 소리 조사 속도로 가고, 큰 소리(폭발)는 추적 속도로 간다. 조사를 마치면 보행 속도.
	AI->InvestigateNoise(FVector(800.0f, 0.0f, 100.0f), TEXT("Gunshot"));
	TestEqual(TEXT("총성은 소리 조사 속도"), Movement->MaxWalkSpeed, Zombie->GetStats().InvestigateSpeed);
	TestTrue(TEXT("소리 조사는 보행보다 빠르고 추적보다 느림"), WalkSpeed < Zombie->GetStats().InvestigateSpeed && Zombie->GetStats().InvestigateSpeed < ChaseSpeed);
	AI->InvestigateNoise(FVector(800.0f, 0.0f, 100.0f), TEXT("Explosion"));
	TestEqual(TEXT("폭발은 추적 속도"), Movement->MaxWalkSpeed, ChaseSpeed);
	AI->FinishInvestigation();
	TestEqual(TEXT("조사를 마치면 보행 속도"), Movement->MaxWalkSpeed, WalkSpeed);
	TestEqual(TEXT("일반 좀비 체력 기본 200"), GetDefault<UPDZombieStatsData>()->MaxHealth, 200.0f);
	TestEqual(TEXT("못 닿는 표적 위협 5초·무시 30초"), Zombie->GetUnreachableTauntSeconds() + Zombie->GetUnreachableIgnoreSeconds(), 35.0f);

	UPDAbilitySystemComponent* PlayerASC = Player->GetPDAbilitySystemComponent();
	UPDAbilitySystemComponent* ZombieASC = Zombie->GetPDAbilitySystemComponent();
	if (!TestNotNull(TEXT("플레이어 ASC"), PlayerASC) || !TestNotNull(TEXT("좀비 ASC"), ZombieASC)) return false;
	const FVector ShotLocation = Player->GetActorLocation();
	const FVector LastSeenLocation = ShotLocation - FVector(0.0f, 1000.0f, 0.0f);

	// 시야 거리 밖에서 직접 맞으면 맞으면 쏜 사람을 아는 시간 동안 그 사람이 보이는 것처럼 쫓는다(쏜 자리 수색이 아님).
	TestTrue(TEXT("맞으면 쏜 사람을 아는 시간 기본 6초"), GetDefault<UPDZombieStatsData>()->HitAwarenessSeconds == 6.0f);
	TestTrue(TEXT("시야 밖 50m에서 사수에게 피해"), UPDGE_Damage::ApplyDamage(*PlayerASC, *ZombieASC, 5.0f, Player));
	TestTrue(TEXT("멀리서 맞으면 쏜 사람을 바로 표적으로 앎"), AI->IsTargetVisible() && AI->GetTarget() == Player);
	Player->SetActorLocation(ShotLocation + FVector(0.0f, 600.0f, 0.0f));
	AI->RefreshDecision();
	TestTrue(TEXT("아는 시간 동안은 사수가 움직여도 계속 쫓음"), AI->IsTargetVisible() && AI->GetTarget() == Player);
	AI->RevealedUntil = -1.0f;
	AI->RefreshDecision();
	TestFalse(TEXT("아는 시간이 지나면 시야 밖 사수를 놓침"), AI->IsTargetVisible());
	AI->FinishSearch();
	AI->NotifyReturnedHome();
	Player->SetActorLocation(ShotLocation);

	// 아는 시간을 끄면 맞은 순간 사수 위치만 수색 단서로 쓴다.
	UPDZombieStatsData& HitStats = const_cast<UPDZombieStatsData&>(Zombie->GetStats());
	TGuardValue<float> NoHitAwareness(HitStats.HitAwarenessSeconds, 0.0f);
	Player->SetActorLocation(LastSeenLocation);
	AI->TargetSensing->RememberVisibleTarget(*Player);
	AI->TargetSensing->MarkTargetLost();
	AI->LostSightTime = -1.0f;
	Player->SetActorLocation(ShotLocation);
	TestTrue(TEXT("시야 밖 50m에서 플레이어 피해를 적용"), UPDGE_Damage::ApplyDamage(*PlayerASC, *ZombieASC, 5.0f, Player));
	TestTrue(TEXT("직접 맞으면 시야 밖 사수 위치가 수색 단서"), AI->HasLastSeen());
	TestTrue(TEXT("피격으로 흥분 목소리를 재생"), Zombie->IsVoiceAgitated());
	TestFalse(TEXT("피격만으로 사수가 보이는 상태가 되지 않음"), AI->IsTargetVisible());
	TestEqual(TEXT("피격 순간 위치를 수색 단서로 기록"), AI->GetSearchLocation(), ShotLocation);
	TestEqual(TEXT("피격이 기존 목격 위치를 덮어쓰지 않음"), AI->GetLastSeenLocation(), LastSeenLocation);

	Player->SetActorLocation(ShotLocation + FVector(0.0f, 600.0f, 0.0f));
	AI->RefreshDecision();
	TestEqual(TEXT("보이지 않는 사수의 이동을 계속 추적하지 않음"), AI->GetSearchLocation(), ShotLocation);
	TestTrue(TEXT("새 위치에서 추가 피해를 적용"), UPDGE_Damage::ApplyDamage(*PlayerASC, *ZombieASC, 5.0f, Player));
	TestEqual(TEXT("추가 피격으로 단서 위치 갱신"), AI->GetSearchLocation(), Player->GetActorLocation());
	AI->FinishSearch();
	TestFalse(TEXT("피격 위치를 수색한 뒤 오래된 목격 위치를 다시 수색하지 않음"), AI->HasLastSeen());

	Zombie->SetActorLocation(Home + FVector(Zombie->GetLeashRadius() + 100.0f, 0.0f, 0.0f));
	AI->RefreshDecision();
	TestTrue(TEXT("이탈 거리를 벗어나면 복귀 필요"), AI->ShouldReturnHome());
	Zombie->SetActorLocation(Home + FVector(Zombie->GetHomeAcceptanceRadius() + 50.0f, 0.0f, 0.0f));
	AI->RefreshDecision();
	TestFalse(TEXT("이탈 거리 안이면 복귀 불필요"), AI->ShouldReturnHome());
	AI->TargetSensing->RememberNoise(Zombie->GetActorLocation());
	AI->NoiseTime = 4.0f;
	AI->FinishInvestigation();
	TestTrue(TEXT("조사 뒤 원래 자리에서 떨어져 있으면 복귀 필요"), AI->ShouldReturnHome());
	AI->NotifyReturnedHome();
	TestFalse(TEXT("복귀 완료 후 복귀 불필요"), AI->ShouldReturnHome());

	// 이미 쫓던 표적이 바로 등 뒤에 있으면 시야각 밖이어도 놓치지 않고, 등 뒤로 멀어지면 놓친다.
	const float Contact = Zombie->GetCapsuleComponent()->GetScaledCapsuleRadius() + Player->GetSimpleCollisionRadius();
	const FVector Backward = -Zombie->GetActorForwardVector().GetSafeNormal2D();
	Player->SetActorLocation(Zombie->GetActorLocation() + Backward * (Contact + 100.0f));
	AI->CurrentTarget = Player;
	AI->RefreshDecision();
	TestTrue(TEXT("쫓던 표적이 바로 등 뒤면 어그로 유지"), AI->IsTargetVisible());
	TestTrue(TEXT("보이는 표적을 바라봄(소리·단서보다 우선)"), Zombie->GetLookTarget().Actor == Player);
	Player->SetActorLocation(Zombie->GetActorLocation() + Backward * (Contact + Zombie->GetStats().CloseAwarenessRange + 300.0f));
	AI->RefreshDecision();
	TestFalse(TEXT("등 뒤로 멀어지면 놓침"), AI->IsTargetVisible());
	TestTrue(TEXT("놓친 위치를 수색 단서로 기억"), AI->HasLastSeen());
	AI->FinishSearch();
	AI->NotifyReturnedHome();

	// 포위: 못 닿는 표적을 숨어 기다리는 동안은 표적이 안 보여도 유지하고, 벽 너머를 쳐다보지 않는다.
	using ESiege = APDZombieController::ESiege;
	TestTrue(TEXT("숨어 기다리기 기본 켬·20초"),
		GetDefault<UPDZombieStatsData>()->bHideWhenUnreachable && GetDefault<UPDZombieStatsData>()->HideWaitSeconds == 20.0f);
	const FVector Unseen = Zombie->GetActorLocation() + Backward * 1000.0f;
	Player->SetActorLocation(Unseen);
	AI->CurrentTarget = Player;
	AI->BeginSiege(*Player);
	AI->RefreshDecision();
	TestTrue(TEXT("숨어 기다리는 동안 안 보이는 표적 유지"), AI->IsHiding() && AI->IsTargetVisible() && AI->GetTarget() == Player);
	TestFalse(TEXT("숨어 기다리는 동안 표적을 쳐다보지 않음"), Zombie->GetLookTarget().bActive);
	AI->NoticeDamageSource(*Player);
	TestTrue(TEXT("숨은 채 맞으면 자리 다시 고르기 신호"), AI->ConsumeHideCompromised());
	TestFalse(TEXT("신호는 한 번만"), AI->ConsumeHideCompromised());
	Player->SetActorLocation(Zombie->GetActorLocation() +
		Backward * (Zombie->GetLoseSightRadius() + Zombie->GetStats().HideSearchRadius + 500.0f));
	AI->RefreshDecision();
	TestTrue(TEXT("표적이 멀리 떠나면 포위를 끝냄"), AI->GetSiege() == ESiege::None && !AI->IsTargetVisible());
	AI->FinishSearch();
	AI->NotifyReturnedHome();

	// 길이 생기면 뛰쳐나가 쫓는다: 다시 보일 때까지 표적을 유지하고, 시간이 지나면 뛰쳐나온 순간의 위치부터 수색한다.
	Player->SetActorLocation(Unseen);
	AI->CurrentTarget = Player;
	AI->BeginSiege(*Player);
	AI->BeginPounce();
	AI->RefreshDecision();
	TestTrue(TEXT("뛰쳐나가는 동안 표적 유지"), AI->GetSiege() == ESiege::Pouncing && AI->IsTargetVisible());
	TestTrue(TEXT("뛰쳐나가면 표적을 바라봄"), Zombie->GetLookTarget().Actor == Player);
	AI->PounceUntil = -1.0f;
	AI->RefreshDecision();
	TestTrue(TEXT("시간 안에 못 보면 평소 시야 규칙으로"), AI->GetSiege() == ESiege::None && !AI->IsTargetVisible());
	TestTrue(TEXT("뛰쳐나온 순간의 표적 위치를 수색"), AI->HasLastSeen() && AI->GetLastSeenLocation().Equals(Unseen, 1.0f));
	AI->FinishSearch();
	AI->NotifyReturnedHome();

	// 길이 끝까지 이어지지 않는 표적이 가려져 안 보이게 되면 수색 대신 숨어 기다린다. 흥미를 잃은 뒤에는 다시 포위하지 않는다.
	AI->CurrentTarget = Player;
	AI->SetChasePathPartial(true);
	AI->RefreshDecision();
	TestTrue(TEXT("못 닿는 표적을 놓치면 숨어 기다림"), AI->IsHiding() && AI->IsTargetVisible());
	AI->FinishBlockedChase(*Player);
	TestTrue(TEXT("기다리기가 끝나면 흥미를 잃음"), AI->GetSiege() == ESiege::None && !AI->IsTargetVisible());
	AI->CurrentTarget = Player;
	AI->SetChasePathPartial(true);
	AI->RefreshDecision();
	TestFalse(TEXT("무시 중인 표적은 다시 포위하지 않음"), AI->IsHiding() || AI->IsTargetVisible());
	AI->BlockedTarget.Reset();
	AI->SetChasePathPartial(false);
	AI->FinishSearch();
	AI->NotifyReturnedHome();

	// 시야 수집 없이 표적 판단만 본다.
	AI->CurrentTarget = Player;
	TestTrue(TEXT("보이는 표적"), AI->BuildDecision().bTargetVisible);
	TestFalse(TEXT("사거리 밖 표적은 공격 불가"), AI->BuildDecision().bCanAttack);
	Player->SetActorLocation(InFront(*Zombie, *Player, 30.0f));
	TestTrue(TEXT("사거리 안 표적은 공격 가능"), AI->BuildDecision().bCanAttack);
	TestTrue(TEXT("공격 시작"), Zombie->StartAttack(Player));
	AI->CurrentTarget = nullptr;
	TestTrue(TEXT("공격 중에는 공격 판단 유지"), AI->BuildDecision().bCanAttack);

	Zombie->GetHealthComponent()->Kill(nullptr, nullptr);
	TestTrue(TEXT("사망하면 행동 정지"), AI->bBehaviorStopped);
	TestFalse(TEXT("사망하면 판단 정보 초기화"), AI->CanAttack() || AI->HasNoise() || AI->HasLastSeen());
	TestNull(TEXT("사망하면 표적 해제"), AI->GetTarget());

	// 할 일이 없고 플레이어가 멀 때만 판단 간격을 늘린다.
	TestEqual(TEXT("할 일이 있으면 기본 판단 간격"), APDZombieController::ChooseRefreshInterval(true, 100000.0f), 0.25f);
	TestEqual(TEXT("플레이어가 가까우면 기본 판단 간격"), APDZombieController::ChooseRefreshInterval(false, 2000.0f), 0.25f);
	TestEqual(TEXT("할 일 없이 멀면 긴 판단 간격"), APDZombieController::ChooseRefreshInterval(false, 4000.0f), 1.0f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDZombieCrowdTest,
	"PADO.AI.Zombie.Crowd",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDZombieCrowdTest::RunTest(const FString& Parameters)
{
	auto Yaw = [](const FVector& Direction) { return FMath::RadiansToDegrees(FMath::Atan2(Direction.Y, Direction.X)); };
	const FVector Target(0.0f, 0.0f, 100.0f);
	TArray<FVector> Directions;

	UPDZombieSubsystem::ComputeApproachDirections(Target, {FVector(1000.0f, 0.0f, 100.0f)}, Directions);
	TestTrue(TEXT("혼자면 자기 쪽 방향"), Directions.Num() == 1 && Directions[0].Equals(FVector::ForwardVector, 0.01f));

	// 한쪽에 몰려 오는 세 마리는 45도 간격으로 벌어지고, 놓인 순서(오른쪽→왼쪽)를 유지한다.
	const TArray<FVector> Three = {FVector(1000.0f, 0.0f, 100.0f), FVector(1000.0f, 100.0f, 100.0f), FVector(1000.0f, -100.0f, 100.0f)};
	UPDZombieSubsystem::ComputeApproachDirections(Target, Three, Directions);
	TestTrue(TEXT("가운데 좀비는 가운데 자리"), FMath::Abs(Yaw(Directions[0])) < 1.0f);
	TestTrue(TEXT("왼쪽 좀비는 왼쪽 자리"), FMath::IsNearlyEqual(Yaw(Directions[1]), 45.0f, 1.0f));
	TestTrue(TEXT("오른쪽 좀비는 오른쪽 자리"), FMath::IsNearlyEqual(Yaw(Directions[2]), -45.0f, 1.0f));

	// 많이 몰려도 앞쪽 반원(180도) 안에서만 나눠 뒤쪽 퇴로를 비운다.
	TArray<FVector> Many;
	for (int32 Index = 0; Index < 7; ++Index) Many.Add(FVector(1000.0f, -60.0f + Index * 20.0f, 100.0f));
	UPDZombieSubsystem::ComputeApproachDirections(Target, Many, Directions);
	bool bAllFront = true;
	float MinYaw = 180.0f;
	float MaxYaw = -180.0f;
	for (const FVector& Direction : Directions)
	{
		bAllFront &= FVector::DotProduct(Direction, FVector::ForwardVector) >= -0.01f;
		MinYaw = FMath::Min(MinYaw, Yaw(Direction));
		MaxYaw = FMath::Max(MaxYaw, Yaw(Direction));
	}
	TestTrue(TEXT("모든 자리가 앞쪽 반원 안"), bAllFront);
	TestTrue(TEXT("자리 범위는 최대 180도"), MaxYaw - MinYaw <= 180.0f + 0.5f);
	TestTrue(TEXT("일곱 마리는 반원을 고르게 나눔"), FMath::IsNearlyEqual(MaxYaw - MinYaw, 180.0f, 1.0f));

	// 숨을 자리: 표적 눈에서 가슴·머리가 모두 벽에 가려지는 후보만, 이미 잡힌 자리와 떨어진 가까운 순으로 고른다.
	PDZombieTests::FWorldScope Scope;
	if (!TestNotNull(TEXT("테스트 World"), Scope.World)) return false;
	UWorld& World = *Scope.World;
	AActor* Wall = World.SpawnActor<AActor>();
	UBoxComponent* WallBox = NewObject<UBoxComponent>(Wall);
	Wall->SetRootComponent(WallBox);
	WallBox->SetMobility(EComponentMobility::Static);
	WallBox->InitBoxExtent(FVector(20.0f, 300.0f, 150.0f));
	WallBox->SetWorldLocation(FVector(500.0f, 0.0f, 150.0f));
	WallBox->SetCollisionObjectType(ECC_WorldStatic);
	WallBox->SetCollisionResponseToAllChannels(ECR_Block);
	WallBox->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	WallBox->RegisterComponent();
	const FVector Eye(0.0f, 0.0f, 160.0f);
	const float HalfHeight = 90.0f;
	const TArray<FVector> Candidates = {FVector(1000.0f, 2000.0f, 0.0f), FVector(1000.0f, 0.0f, 0.0f), FVector(1000.0f, 100.0f, 0.0f)};
	const FCollisionQueryParams Params;
	TestEqual(TEXT("벽 옆으로 보이는 자리는 건너뛰고 벽 뒤 자리를 고름"),
		UPDZombieSubsystem::PickHiddenPoint(World, Eye, Candidates, 0, HalfHeight, {}, 200.0f, Params), 1);
	TestEqual(TEXT("다른 좀비가 잡은 자리 근처는 고르지 않음"),
		UPDZombieSubsystem::PickHiddenPoint(World, Eye, Candidates, 0, HalfHeight, {FVector(1000.0f, 0.0f, 0.0f)}, 200.0f, Params), static_cast<int32>(INDEX_NONE));
	TestEqual(TEXT("충분히 떨어진 벽 뒤 자리는 따로 고름"),
		UPDZombieSubsystem::PickHiddenPoint(World, Eye, Candidates, 0, HalfHeight, {FVector(1000.0f, 0.0f, 0.0f)}, 50.0f, Params), 2);
	TestEqual(TEXT("높은 곳에서 내려다보면 낮은 벽 뒤도 보임"),
		UPDZombieSubsystem::PickHiddenPoint(World, FVector(0.0f, 0.0f, 1000.0f), Candidates, 0, HalfHeight, {}, 200.0f, Params), static_cast<int32>(INDEX_NONE));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDZombieAnimTest,
	"PADO.AI.Zombie.Anim",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDZombieAnimTest::RunTest(const FString& Parameters)
{
	using Anim = UPDZombieAnimInstance;
	// 공격 반전: 공격 중엔 그 공격 값, 끝난 뒤엔 몽타주가 풀릴 때까지 유지, 다 풀리면 끔.
	TestTrue(TEXT("반전 공격 중이면 반전"), Anim::ResolveMirrorAttack(false, true, true, true));
	TestFalse(TEXT("반전 안 한 공격이면 끔"), Anim::ResolveMirrorAttack(true, true, false, true));
	TestTrue(TEXT("공격이 끝나도 몽타주가 남아 있으면 유지"), Anim::ResolveMirrorAttack(true, false, false, true));
	TestFalse(TEXT("몽타주가 다 풀리면 끔"), Anim::ResolveMirrorAttack(true, false, false, false));
	TestFalse(TEXT("공격 밖에서 새로 켜지지 않음"), Anim::ResolveMirrorAttack(false, false, true, true));
	// 기울기: 오른쪽으로 돌면 오른쪽(+), 속도가 0이면 기울지 않음, 최대 각도 제한.
	TestTrue(TEXT("오른쪽 회전은 오른쪽으로 기욺"), Anim::ComputeLeanDegrees(100.0f, 1.0f, 10.0f, 0.05f) > 0.0f);
	TestEqual(TEXT("제자리 회전은 기울지 않음"), Anim::ComputeLeanDegrees(300.0f, 0.0f, 10.0f, 0.05f), 0.0f);
	TestEqual(TEXT("기울기 최대 제한"), Anim::ComputeLeanDegrees(-2000.0f, 1.0f, 10.0f, 0.05f), -10.0f);
	// 제자리에서 돌 때만 다리에 걸음 속도를 넣는다(회전 속도에 비례, 상한까지). 걷는 중이거나 느린 회전은 0.
	TestEqual(TEXT("제자리에서 돌면 걸음 속도"), Anim::ComputeTurnStepSpeed(-130.0f, 0.0f, 20.0f, 0.5f, 70.0f), 65.0f);
	TestEqual(TEXT("제자리걸음 속도 상한"), Anim::ComputeTurnStepSpeed(400.0f, 0.0f, 20.0f, 0.5f, 70.0f), 70.0f);
	TestEqual(TEXT("느린 회전은 제자리걸음 없음"), Anim::ComputeTurnStepSpeed(15.0f, 0.0f, 20.0f, 0.5f, 70.0f), 0.0f);
	TestEqual(TEXT("걷는 중에는 제자리걸음 없음"), Anim::ComputeTurnStepSpeed(130.0f, 70.0f, 20.0f, 0.5f, 70.0f), 0.0f);
	// 달리기 상체: 시작 속도 이하 0, 최대 속도 이상 최대 비율, 그 사이 직선.
	TestEqual(TEXT("느리면 달리기 상체 없음"), Anim::ComputeUpperRunAlpha(150.0f, 300.0f, 500.0f, 0.6f), 0.0f);
	TestEqual(TEXT("중간 속도는 비례"), Anim::ComputeUpperRunAlpha(400.0f, 300.0f, 500.0f, 0.6f), 0.3f);
	TestEqual(TEXT("빠르면 최대 비율"), Anim::ComputeUpperRunAlpha(600.0f, 300.0f, 500.0f, 0.6f), 0.6f);
	TestEqual(TEXT("최대 비율 0이면 끔"), Anim::ComputeUpperRunAlpha(600.0f, 300.0f, 500.0f, 0.0f), 0.0f);
	// 기울이기 회전은 위쪽을 지정한 방향으로 그 각도만큼 기울인다.
	const FVector Tilted = Anim::MakeTilt(FVector::UpVector, FVector::RightVector, 10.0f).RotateVector(FVector::UpVector);
	TestTrue(TEXT("오른쪽으로 기울이면 위쪽이 오른쪽으로"), Tilted.Y > 0.0f);
	TestEqual(TEXT("기울기 각도 유지"), static_cast<float>(FMath::RadiansToDegrees(FMath::Acos(Tilted.Z))), 10.0f, 0.1f);
	// 바라보기: 오른쪽 30도 위 표적은 그대로, 너무 옆은 제한, 등 뒤는 포기.
	float Yaw = 0.0f;
	float Pitch = 0.0f;
	const FVector Eye(0.0f, 0.0f, 150.0f);
	TestTrue(TEXT("앞쪽 표적은 바라봄"), Anim::ComputeLookAngles(FRotator::ZeroRotator, Eye,
		Eye + FRotator(10.0f, 30.0f, 0.0f).Vector() * 500.0f, 70.0f, 35.0f, 120.0f, Yaw, Pitch));
	TestEqual(TEXT("좌우 각도"), Yaw, 30.0f, 0.5f);
	TestEqual(TEXT("위아래 각도"), Pitch, 10.0f, 0.5f);
	TestTrue(TEXT("옆 100도는 70도까지만"), Anim::ComputeLookAngles(FRotator::ZeroRotator, Eye,
		Eye + FRotator(0.0f, 100.0f, 0.0f).Vector() * 500.0f, 70.0f, 35.0f, 120.0f, Yaw, Pitch) && FMath::IsNearlyEqual(Yaw, 70.0f));
	TestFalse(TEXT("등 뒤 150도는 고개를 돌리지 않음"), Anim::ComputeLookAngles(FRotator::ZeroRotator, Eye,
		Eye + FRotator(0.0f, 150.0f, 0.0f).Vector() * 500.0f, 70.0f, 35.0f, 120.0f, Yaw, Pitch));
	// 피격 스프링: 밀린 방향으로 꺾였다가 1초 안에 거의 돌아온다.
	FVector2D Angle = FVector2D::ZeroVector;
	FVector2D Velocity(260.0f, 0.0f);
	Anim::StepHitSpring(Angle, Velocity, 180.0f, 0.45f, 0.08f);
	TestTrue(TEXT("밀린 방향으로 꺾임"), Angle.X > 5.0f && FMath::Abs(Angle.Y) < 0.01f);
	for (int32 Index = 0; Index < 12; ++Index) Anim::StepHitSpring(Angle, Velocity, 180.0f, 0.45f, 0.1f);
	TestTrue(TEXT("1초 안에 거의 원래대로"), Angle.Size() < 1.0f);
	// 기본 피격 값(520도/초, 강성 120, 감쇠 0.5): 한 발에 약 25도까지 꺾이고 1초 안에 돌아온다.
	Angle = FVector2D::ZeroVector;
	Velocity = FVector2D(520.0f, 0.0f);
	Anim::StepHitSpring(Angle, Velocity, 120.0f, 0.5f, 0.11f);
	TestTrue(TEXT("한 발에 20~30도 꺾임"), Angle.X > 20.0f && Angle.X < 30.0f);
	for (int32 Index = 0; Index < 9; ++Index) Anim::StepHitSpring(Angle, Velocity, 120.0f, 0.5f, 0.1f);
	TestTrue(TEXT("기본 값도 1초 안에 원래대로"), Angle.Size() < 1.0f);
	// 던지기 자세: 처음 0, 준비 중 뒤로 젖힘, 손 놓은 직후 가장 숙이고 골반을 낮춤, 끝난 뒤 일부 유지, 시점 없으면 0.
	float Lean = 0.0f;
	float Dip = 0.0f;
	Anim::ComputeThrowPose(0.0f, 0.4f, 0.7f, Lean, Dip);
	TestTrue(TEXT("던지기 시작은 바른 자세"), Lean == 0.0f && Dip == 0.0f);
	Anim::ComputeThrowPose(0.22f, 0.4f, 0.7f, Lean, Dip);
	TestEqual(TEXT("준비 중 가장 젖힘"), Lean, -1.0f, 0.001f);
	Anim::ComputeThrowPose(0.52f, 0.4f, 0.7f, Lean, Dip);
	TestTrue(TEXT("손 놓은 직후 가장 숙이고 낮춤"), FMath::IsNearlyEqual(Lean, 1.0f, 0.001f) && FMath::IsNearlyEqual(Dip, 1.0f, 0.001f));
	Anim::ComputeThrowPose(2.0f, 0.4f, 0.7f, Lean, Dip);
	TestTrue(TEXT("동작 끝 뒤 일부 유지(몽타주가 풀며 0)"), FMath::IsNearlyEqual(Lean, 0.6f) && FMath::IsNearlyEqual(Dip, 0.7f));
	Anim::ComputeThrowPose(0.3f, 0.0f, 0.7f, Lean, Dip);
	TestTrue(TEXT("손 놓는 시점이 없으면 보정 없음"), Lean == 0.0f && Dip == 0.0f);
	// 상체 동작 걸쇠: 빨라지면 바로 켜지고, 잠깐 느려져서는 꺼지지 않으며, 오래 느리면 꺼진다.
	bool bLatch = false;
	float Below = 0.0f;
	Anim::UpdateLatch(bLatch, Below, 150.0f, 110.0f, 80.0f, 1.2f, 0.1f);
	TestTrue(TEXT("빨라지면 켜짐"), bLatch);
	for (int32 Index = 0; Index < 4; ++Index) Anim::UpdateLatch(bLatch, Below, 20.0f, 110.0f, 80.0f, 1.2f, 0.1f);
	TestTrue(TEXT("0.4초 잠깐 느려져도 유지(수색 지점)"), bLatch);
	Anim::UpdateLatch(bLatch, Below, 150.0f, 110.0f, 80.0f, 1.2f, 0.1f);
	for (int32 Index = 0; Index < 13; ++Index) Anim::UpdateLatch(bLatch, Below, 70.0f, 110.0f, 80.0f, 1.2f, 0.1f);
	TestFalse(TEXT("1.2초 넘게 느리면 꺼짐(배회 걷기로 돌아옴)"), bLatch);

	// 컴포넌트 공간 변환: 메시가 -90도 돌아가 있어도 월드에서 오른쪽으로 기운 결과가 같다.
	const FQuat Component = FRotator(0.0f, -90.0f, 0.0f).Quaternion();
	const FQuat WorldTilt = Anim::MakeTilt(FVector::UpVector, FVector::RightVector, 10.0f);
	const FQuat Local = Anim::ToComponentSpace(WorldTilt, Component);
	TestTrue(TEXT("컴포넌트 공간 회전을 월드로 되돌리면 같음"), (Component * Local * Component.Inverse()).Equals(WorldTilt, 1.e-3f));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDZombieNoiseTest,
	"PADO.AI.Zombie.Noise",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDZombieNoiseTest::RunTest(const FString& Parameters)
{
	using namespace PDZombieTests;
	FBalanceScope Balance;
	// 생성 예산은 데이터 에셋의 1~4인 값을 따른다.
	Balance.Data->RaidSpawnBudget = FPDZombiePlayerCountValues(4, 13, 0, 10);
	TestEqual(TEXT("총성 1점"), PDZombieNoiseRules::GetPoints(TEXT("Gunshot")), 1);
	TestEqual(TEXT("폭발 3점"), PDZombieNoiseRules::GetPoints(TEXT("Explosion")), 3);
	TestEqual(TEXT("그 밖의 소음은 0점"), PDZombieNoiseRules::GetPoints(TEXT("Run")), 0);
	TestEqual(TEXT("1명 예산 4"), PDZombieNoiseRules::GetRaidBudget(1), 4);
	TestEqual(TEXT("2명 예산은 데이터 에셋 값 반영"), PDZombieNoiseRules::GetRaidBudget(2), 13);
	TestEqual(TEXT("3명 예산은 0으로 설정 가능"), PDZombieNoiseRules::GetRaidBudget(3), 0);
	TestEqual(TEXT("4명 예산 10"), PDZombieNoiseRules::GetRaidBudget(4), 10);
	TestEqual(TEXT("범위 밖 인원은 가까운 값"), PDZombieNoiseRules::GetRaidBudget(0), 4);
	// 생성 포인트는 시선(수평 반각 60도) 안에 있을 때만 보이는 것으로 본다.
	const FVector Eye = FVector::ZeroVector;
	TestTrue(TEXT("정면 포인트는 화면 안"), PDZombieNoiseRules::IsInView(Eye, FRotator::ZeroRotator, FVector(2000.0f, 0.0f, 0.0f)));
	TestTrue(TEXT("50도 옆은 화면 안"), PDZombieNoiseRules::IsInView(Eye, FRotator::ZeroRotator,
		FRotator(0.0f, 50.0f, 0.0f).Vector() * 2000.0f));
	TestFalse(TEXT("70도 옆은 화면 밖"), PDZombieNoiseRules::IsInView(Eye, FRotator::ZeroRotator,
		FRotator(0.0f, 70.0f, 0.0f).Vector() * 2000.0f));
	TestFalse(TEXT("등 뒤는 화면 밖"), PDZombieNoiseRules::IsInView(Eye, FRotator::ZeroRotator, FVector(-2000.0f, 0.0f, 0.0f)));
	TestTrue(TEXT("내려다봐도 앞쪽은 화면 안"), PDZombieNoiseRules::IsInView(Eye, FRotator(-60.0f, 0.0f, 0.0f), FVector(2000.0f, 0.0f, 0.0f)));
	TestTrue(TEXT("가까운 제외 거리는 확인 거리보다 짧음"),
		Balance.Data->SpawnNearBlockDistance < Balance.Data->SpawnVisibleDistance);

	FWorldScope Scope;
	if (!TestNotNull(TEXT("테스트 World"), Scope.World)) return false;
	UWorld& World = *Scope.World;
	UPDZombieNoiseSubsystem* Noise = UPDZombieNoiseSubsystem::Get(&World);
	ATPSCharacterBase* Player = SpawnPlayer(World, FVector(0.0f, 0.0f, 100.0f));
	APDZombieNoiseZone* Zone = World.SpawnActor<APDZombieNoiseZone>(FVector(0.0f, 0.0f, 100.0f), FRotator::ZeroRotator);
	// 플레이어 시야 확인 거리 밖에 둬 보이는 포인트로 걸러지지 않게 한다.
	APDZombieSpawnPoint* Point = World.SpawnActor<APDZombieSpawnPoint>(
		FVector(Balance.Data->SpawnVisibleDistance + 500.0f, 0.0f, 100.0f), FRotator::ZeroRotator);
	if (!TestNotNull(TEXT("소음 서브시스템"), Noise) || !TestNotNull(TEXT("플레이어"), Player) ||
		!TestNotNull(TEXT("소음 구역"), Zone) || !TestNotNull(TEXT("생성 포인트"), Point))
	{
		return false;
	}
	Point->SetZombieClass(APDZombie::StaticClass());
	Zone->SetSpawnPoints({Point});
	Noise->RegisterZone(*Zone);

	FPDNoiseMessage Shot;
	Shot.Location = Player->GetActorLocation();
	Shot.Instigator = Player;
	Shot.NoiseTag = TEXT("Gunshot");
	APDRaidGameState* PendingRaid = World.SpawnActor<APDRaidGameState>();
	if (!TestNotNull(TEXT("레이드 GameState"), PendingRaid)) return false;
	World.SetGameState(PendingRaid);
	TestEqual(TEXT("레이드 시작 확정 전 예산 없음"), Noise->GetRemainingBudget(), 0);
	Noise->ReceiveNoise(Shot);
	TestEqual(TEXT("시작 전 소음은 점수에 포함하지 않음"), Noise->GetZoneScore(*Zone), 0);
	World.SetGameState(nullptr);
	for (int32 Index = 0; Index < 9; ++Index) Noise->ReceiveNoise(Shot);
	TestEqual(TEXT("총성 9발이면 9점"), Noise->GetZoneScore(*Zone), 9);
	Noise->DecayScores();
	TestEqual(TEXT("2초마다 1점 감소"), Noise->GetZoneScore(*Zone), 8);
	FPDNoiseMessage Outside = Shot;
	Outside.Location = FVector(50000.0f, 0.0f, 100.0f);
	Noise->ReceiveNoise(Outside);
	FPDNoiseMessage NoPlayer = Shot;
	NoPlayer.Instigator = nullptr;
	Noise->ReceiveNoise(NoPlayer);
	TestEqual(TEXT("구역 밖·플레이어가 아닌 소음은 세지 않음"), Noise->GetZoneScore(*Zone), 8);

	FPDNoiseMessage Boom = Shot;
	Boom.NoiseTag = TEXT("Explosion");
	Noise->ReceiveNoise(Boom);
	const int32 First = Noise->GetSpawnedCount();
	TestTrue(TEXT("10점이면 생성 포인트에서 1~2마리"), First >= 1 && First <= 2);
	TestEqual(TEXT("생성하면 구역 점수 0"), Noise->GetZoneScore(*Zone), 0);
	TestEqual(TEXT("생성 수만큼 레이드 예산 소비(1명 예산 4)"), Noise->GetRemainingBudget(), 4 - First);
	TArray<APDZombie*> Spawned;
	for (TActorIterator<APDZombie> It(&World); It; ++It) Spawned.Add(*It);
	TestEqual(TEXT("생성된 좀비 수"), Spawned.Num(), First);
	bool bSpawnInfo = !Spawned.IsEmpty();
	for (const APDZombie* Spawn : Spawned)
	{
		bSpawnInfo &= Spawn->GetZombieRole() == EPDZombieRole::NoiseSpawned &&
			Spawn->GetHomeLocation().Equals(Point->GetActorLocation(), 1.0f);
	}
	TestTrue(TEXT("생성 개체 표시와 출발 포인트 기억"), bSpawnInfo);

	for (int32 Index = 0; Index < 10; ++Index) Noise->ReceiveNoise(Shot);
	TestEqual(TEXT("재사용 대기 중에는 생성하지 않음"), Noise->GetSpawnedCount(), First);
	TestEqual(TEXT("생성을 보류하면 점수 유지"), Noise->GetZoneScore(*Zone), 10);

	APDZombieController* AI = Spawned.IsEmpty() ? nullptr : Cast<APDZombieController>(Spawned[0]->GetController());
	if (TestNotNull(TEXT("생성된 좀비 AI"), AI))
	{
		TestTrue(TEXT("생성 개체는 소음 위치를 먼저 조사"), AI->HasNoise());
		TestTrue(TEXT("폭발로 생긴 개체는 큰 소리로 조사(더 넓게·오래)"), AI->IsLoudNoise());
		// 생성 개체는 소음 위치까지 추적 속도로 오고, 도착해 돌아볼 때는 수색 속도로 줄인다.
		const UCharacterMovementComponent* SpawnMovement = Spawned[0]->GetCharacterMovement();
		AI->RefreshDecision();
		const float RushSpeed = SpawnMovement->MaxWalkSpeed;
		AI->SetSearchMovement(APDZombieController::ESearchMovement::Sweep);
		TestTrue(TEXT("돌아볼 때는 추적보다 느림"), SpawnMovement->MaxWalkSpeed < RushSpeed);
		AI->SetSearchMovement(APDZombieController::ESearchMovement::None);
		TestEqual(TEXT("다시 이동하면 추적 속도"), SpawnMovement->MaxWalkSpeed, RushSpeed);
		AI->InvestigateNoise(Point->GetActorLocation(), TEXT("Gunshot"));
		TestFalse(TEXT("총성은 보통 크기 소리"), AI->IsLoudNoise());
		AI->NotifyReturnedHome();
		TestTrue(TEXT("출발 포인트로 돌아오면 곧 사라짐"), Spawned[0]->GetLifeSpan() > 0.0f);
	}

	// 자리 순서: 가운데, 오른쪽, 왼쪽, 오른쪽 2칸, 왼쪽 2칸.
	const float Spacing = PDZombieNoiseRules::SpawnSlotSpacing;
	TestTrue(TEXT("0번 자리는 가운데"), PDZombieNoiseRules::GetSlotLocation(FVector::ZeroVector, FVector::RightVector, 0).Equals(FVector::ZeroVector));
	TestTrue(TEXT("1번 자리는 오른쪽 1칸"), PDZombieNoiseRules::GetSlotLocation(FVector::ZeroVector, FVector::RightVector, 1).Equals(FVector(0.0f, Spacing, 0.0f)));
	TestTrue(TEXT("2번 자리는 왼쪽 1칸"), PDZombieNoiseRules::GetSlotLocation(FVector::ZeroVector, FVector::RightVector, 2).Equals(FVector(0.0f, -Spacing, 0.0f)));
	TestTrue(TEXT("4번 자리는 왼쪽 2칸"), PDZombieNoiseRules::GetSlotLocation(FVector::ZeroVector, FVector::RightVector, 4).Equals(FVector(0.0f, -2.0f * Spacing, 0.0f)));
	// 먼저 나온 개체가 생성 자리에 그대로 서 있어도(테스트 월드에서는 움직이지 않음) 옆자리에서 나와 생성이 끊기지 않는다.
	FString OccupiedReason;
	const int32 Extra = Noise->TrySpawn(*Zone, Shot.Location, Shot.NoiseTag, OccupiedReason);
	TestTrue(TEXT("자리가 막혀도 옆자리에서 생성"), Extra >= 1);
	TArray<APDZombie*> AllSpawned;
	for (TActorIterator<APDZombie> It(&World); It; ++It) AllSpawned.Add(*It);
	bool bApart = true;
	for (int32 A = 0; A < AllSpawned.Num(); ++A)
	{
		for (int32 B = A + 1; B < AllSpawned.Num(); ++B)
		{
			bApart &= FVector::Dist2D(AllSpawned[A]->GetActorLocation(), AllSpawned[B]->GetActorLocation()) > Spacing * 0.5f;
		}
	}
	TestTrue(TEXT("생성 개체끼리 겹치지 않음"), bApart);

	// 생성 포인트 시선 판정(플레이어는 +X를 봄): 등 뒤 20m는 트여 있어도 쓰고, 정면 20m는 안 쓰고, 8m는 방향과 관계없이 안 쓴다.
	const FVector PlayerLocation = Player->GetActorLocation();
	Player->GetController()->SetControlRotation(FRotator::ZeroRotator);
	Point->SetActorLocation(PlayerLocation - FVector(2000.0f, 0.0f, 0.0f));
	TestTrue(TEXT("등 뒤 20m 포인트는 사용"), Noise->IsSpawnPointUsable(*Point, Point->GetActorLocation(), PlayerLocation));
	Point->SetActorLocation(PlayerLocation + FVector(2000.0f, 0.0f, 0.0f));
	TestFalse(TEXT("정면 20m 포인트는 사용 안 함"), Noise->IsSpawnPointUsable(*Point, Point->GetActorLocation(), PlayerLocation));
	Point->SetActorLocation(PlayerLocation - FVector(800.0f, 0.0f, 0.0f));
	TestFalse(TEXT("8m 안은 등 뒤여도 사용 안 함"), Noise->IsSpawnPointUsable(*Point, Point->GetActorLocation(), PlayerLocation));
	Point->SetActorLocation(PlayerLocation - FVector(1050.0f, 0.0f, 0.0f));
	Point->SetActorRotation(FRotator(0.0f, -90.0f, 0.0f));
	const FVector FirstLocation = Point->GetActorLocation();
	const FVector SecondLocation = FirstLocation + Point->GetActorRightVector() * 120.0f;
	TestTrue(TEXT("등 뒤 10.5m 첫 위치 허용"), Noise->IsSpawnPointUsable(*Point, FirstLocation, PlayerLocation));
	TestFalse(TEXT("10m 안으로 들어오는 두 번째 위치 제외"), Noise->IsSpawnPointUsable(*Point, SecondLocation, PlayerLocation));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDZombieDispatchTest,
	"PADO.AI.Zombie.Dispatch",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDZombieDispatchTest::RunTest(const FString& Parameters)
{
	using namespace PDZombieTests;
	using namespace PDZombieDispatchRules;
	FBalanceScope Balance;
	// 회차당 마리 수와 동시 생존 상한(레이드 시작 인원 기준).
	TestEqual(TEXT("1명 회차당 1마리"), GetWaveCount(1), 1);
	TestEqual(TEXT("4명 회차당 4마리"), GetWaveCount(4), 4);
	TestEqual(TEXT("범위 밖 인원은 가까운 값(0명 → 1)"), GetWaveCount(0), 1);
	TestEqual(TEXT("범위 밖 인원은 가까운 값(5명 → 4)"), GetWaveCount(5), 4);
	TestEqual(TEXT("상한 1명 4"), GetAliveCap(1), 4);
	TestEqual(TEXT("상한 2명 6"), GetAliveCap(2), 6);
	TestEqual(TEXT("상한 3명 8"), GetAliveCap(3), 8);
	TestEqual(TEXT("상한 4명 10"), GetAliveCap(4), 10);

	FWorldScope Scope;
	if (!TestNotNull(TEXT("테스트 World"), Scope.World)) return false;
	UWorld& World = *Scope.World;
	UPDZombieDispatchSubsystem* Dispatch = UPDZombieDispatchSubsystem::Get(&World);
	ATPSCharacterBase* Near = SpawnPlayer(World, FVector(2000.0f, 0.0f, 100.0f));
	ATPSCharacterBase* Far = SpawnPlayer(World, FVector(6000.0f, 0.0f, 100.0f));
	// 빅원 자리에는 살아 있는 아무 몸이면 된다(파견은 생존 여부만 본다).
	APDZombie* BigOne = SpawnZombie(World, FVector(-3000.0f, 0.0f, 100.0f));
	APDZombieDispatchPoint* Point = World.SpawnActor<APDZombieDispatchPoint>(FVector(-2000.0f, 0.0f, 100.0f), FRotator::ZeroRotator);
	if (!TestNotNull(TEXT("파견 서브시스템"), Dispatch) || !TestNotNull(TEXT("가까운 플레이어"), Near) ||
		!TestNotNull(TEXT("먼 플레이어"), Far) || !TestNotNull(TEXT("빅원 대역"), BigOne) || !TestNotNull(TEXT("파견 지점"), Point))
	{
		return false;
	}
	Point->SetZombieClass(APDZombie::StaticClass());
	Point->SetExitLocation(FVector(500.0f, 0.0f, 0.0f));
	Dispatch->RegisterPoint(*Point);

	// 빅원을 연결하지 않은 지점은 쓰지 않는다.
	Dispatch->StartSchedule(FGuid::NewGuid(), 1);
	PDTestWorldUtils::AdvanceTimers(World, 57.1f);
	TestEqual(TEXT("빅원 없는 지점은 예고하지 않음"), Dispatch->GetWarningCount(), 0);
	Dispatch->StopSchedule(true);

	// 레이드 시작 57초에 예고, 60초에 첫 파견.
	Point->SetBigOne(BigOne);
	const FGuid RaidA = FGuid::NewGuid();
	Dispatch->StartSchedule(RaidA, 1);
	TestTrue(TEXT("일정 시작"), Dispatch->IsScheduled());
	PDTestWorldUtils::AdvanceTimers(World, 56.9f);
	TestEqual(TEXT("57초 전에는 예고 없음"), Dispatch->GetWarningCount(), 0);
	PDTestWorldUtils::AdvanceTimers(World, 0.2f);
	TestEqual(TEXT("57초에 포효 예고"), Dispatch->GetWarningCount(), 1);
	PDTestWorldUtils::AdvanceTimers(World, 2.9f);
	TestEqual(TEXT("60초 전에는 생성 없음"), Dispatch->GetDispatchedTotal(), 0);
	PDTestWorldUtils::AdvanceTimers(World, 0.2f);
	TestEqual(TEXT("60초에 1명분 1마리 파견"), Dispatch->GetAliveDispatchedCount(), 1);
	APDZombie* First = Dispatch->Dispatched.IsEmpty() ? nullptr : Dispatch->Dispatched[0].Get();
	if (!TestNotNull(TEXT("파견 개체"), First)) return false;
	TestEqual(TEXT("파견 역할"), First->GetZombieRole(), EPDZombieRole::Disruptor);
	APDZombieController* AI = Cast<APDZombieController>(First->GetController());
	if (TestNotNull(TEXT("파견 개체 AI"), AI))
	{
		TestTrue(TEXT("파견 판단"), AI->IsDispatched());
		FVector Exit;
		TestTrue(TEXT("출구를 먼저 지남"), AI->GetDispatchExit(Exit) && Exit.Equals(FVector(-1500.0f, 0.0f, 100.0f), 1.0f));
		TestTrue(TEXT("시야와 관계없이 가장 가까운 유효 참가자를 표적으로"), AI->GetTarget() == Near);
		TestFalse(TEXT("파견 개체는 복귀하지 않음"), AI->ShouldReturnHome());
		TestFalse(TEXT("파견 개체는 수색하지 않음"), AI->HasLastSeen());
		Near->GetHealthComponent()->Kill(nullptr, nullptr);
		AI->RefreshDecision();
		TestTrue(TEXT("표적이 쓰러지면 다음 유효 참가자로"), AI->GetTarget() == Far);
	}

	// 이후 30초마다(생성 27초 뒤 예고, 3초 뒤 생성) 1명 상한 4마리까지.
	for (int32 Wave = 0; Wave < 3; ++Wave)
	{
		PDTestWorldUtils::AdvanceTimers(World, 26.9f);
		PDTestWorldUtils::AdvanceTimers(World, 0.2f);
		PDTestWorldUtils::AdvanceTimers(World, 3.1f);
	}
	TestEqual(TEXT("1명 상한 4마리까지 파견"), Dispatch->GetAliveDispatchedCount(), 4);
	TestEqual(TEXT("예고 4번"), Dispatch->GetWarningCount(), 4);
	PDTestWorldUtils::AdvanceTimers(World, 26.9f);
	PDTestWorldUtils::AdvanceTimers(World, 0.2f);
	TestEqual(TEXT("상한이면 그 회차는 예고도 건너뜀"), Dispatch->GetWarningCount(), 4);
	First->GetHealthComponent()->Kill(nullptr, nullptr);
	TestEqual(TEXT("죽은 개체는 상한에서 빠짐"), Dispatch->GetAliveDispatchedCount(), 3);
	PDTestWorldUtils::AdvanceTimers(World, 29.8f);
	PDTestWorldUtils::AdvanceTimers(World, 0.2f);
	TestEqual(TEXT("상한이 풀리면 다음 주기에 예고"), Dispatch->GetWarningCount(), 5);
	PDTestWorldUtils::AdvanceTimers(World, 3.1f);
	TestEqual(TEXT("다시 상한까지 파견"), Dispatch->GetAliveDispatchedCount(), 4);

	// 예고 뒤 빅원이 쓰러지면 예약 생성을 취소하고 새 파견을 끝낸다. 이미 나온 개체는 남는다.
	if (APDZombie* Some = Dispatch->Dispatched[0].Get()) Some->GetHealthComponent()->Kill(nullptr, nullptr);
	PDTestWorldUtils::AdvanceTimers(World, 26.9f);
	PDTestWorldUtils::AdvanceTimers(World, 0.2f);
	TestEqual(TEXT("빈 자리가 있으면 예고"), Dispatch->GetWarningCount(), 6);
	BigOne->GetHealthComponent()->Kill(nullptr, nullptr);
	PDTestWorldUtils::AdvanceTimers(World, 3.1f);
	TestEqual(TEXT("빅원이 쓰러지면 예약 생성 취소, 나온 개체는 남음"), Dispatch->GetAliveDispatchedCount(), 3);
	TestFalse(TEXT("빅원이 쓰러지면 새 파견 종료"), Dispatch->IsScheduled());
	Dispatch->StartSchedule(RaidA, 1);
	TestFalse(TEXT("같은 레이드 ID는 다시 시작하지 않음"), Dispatch->IsScheduled());

	// 레이드가 끝나면 파견 개체를 정리한다.
	Dispatch->StopSchedule(true);
	TestEqual(TEXT("레이드 종료 시 파견 개체 정리"), Dispatch->GetAliveDispatchedCount(), 0);

	// 4명 레이드는 회차당 4마리. 유효 참가자가 없으면 그 회차를 건너뛴다.
	APDZombie* NewBigOne = SpawnZombie(World, FVector(-3000.0f, 500.0f, 100.0f));
	Point->SetBigOne(NewBigOne);
	Dispatch->StartSchedule(FGuid::NewGuid(), 4);
	PDTestWorldUtils::AdvanceTimers(World, 57.1f);
	PDTestWorldUtils::AdvanceTimers(World, 3.1f);
	TestEqual(TEXT("4명 회차당 4마리"), Dispatch->GetAliveDispatchedCount(), 4);
	const int32 WarningsBefore = Dispatch->GetWarningCount();
	Far->GetHealthComponent()->Kill(nullptr, nullptr);
	PDTestWorldUtils::AdvanceTimers(World, 26.9f);
	PDTestWorldUtils::AdvanceTimers(World, 0.2f);
	TestEqual(TEXT("유효 참가자가 없으면 회차 건너뜀"), Dispatch->GetWarningCount(), WarningsBefore);
	Dispatch->StopSchedule(true);

	// 파견할 때는 쫓기는 수가 적은 사람부터 나눠 맡는다(교체는 기획대로 가장 가까운 사람).
	ATPSCharacterBase* SideA = SpawnPlayer(World, FVector(1000.0f, 1500.0f, 100.0f));
	ATPSCharacterBase* SideB = SpawnPlayer(World, FVector(5000.0f, -1500.0f, 100.0f));
	if (!TestNotNull(TEXT("플레이어 A"), SideA) || !TestNotNull(TEXT("플레이어 B"), SideB)) return false;
	Dispatch->StartSchedule(FGuid::NewGuid(), 2);
	PDTestWorldUtils::AdvanceTimers(World, 57.1f);
	PDTestWorldUtils::AdvanceTimers(World, 3.1f);
	TestEqual(TEXT("2명 회차당 2마리"), Dispatch->GetAliveDispatchedCount(), 2);
	TSet<AActor*> Chased;
	for (const TWeakObjectPtr<APDZombie>& Entry : Dispatch->Dispatched)
	{
		const APDZombieController* Chaser = Entry.IsValid() ? Cast<APDZombieController>(Entry->GetController()) : nullptr;
		if (Chaser) Chased.Add(Chaser->GetTarget());
	}
	TestTrue(TEXT("두 마리가 두 사람을 하나씩 맡음(먼 사람도 맡음)"), Chased.Contains(SideA) && Chased.Contains(SideB));
	Dispatch->StopSchedule(true);

	// 레이드 게임모드는 있는데 시작이 확정되지 않은 월드(세션 없이 PIE로 연 레이드 맵): 실제 일정은 멈추고, 개발 명령 일정은 돈다.
	APDRaidGameState* PendingRaid = World.SpawnActor<APDRaidGameState>();
	if (!TestNotNull(TEXT("레이드 GameState"), PendingRaid)) return false;
	World.SetGameState(PendingRaid);
	Dispatch->StartSchedule(FGuid::NewGuid(), 1);
	PDTestWorldUtils::AdvanceTimers(World, 57.1f);
	TestFalse(TEXT("레이드 시작 확정 전에는 실제 일정이 멈춤"), Dispatch->IsScheduled());
	const int32 BeforeDev = Dispatch->GetDispatchedTotal();
	Dispatch->StartSchedule(FGuid::NewGuid(), 1, false, true);
	PDTestWorldUtils::AdvanceTimers(World, 57.1f);
	PDTestWorldUtils::AdvanceTimers(World, 3.1f);
	TestEqual(TEXT("개발 명령 일정은 레이드 시작 확정 전에도 파견"), Dispatch->GetDispatchedTotal(), BeforeDev + 1);
	Dispatch->StopSchedule(true);
	// Now는 지금 접속 인원으로 회차 수를 정한다(테스트 월드의 PlayerController 수).
	const int32 NowWave = GetWaveCount(World.GetNumPlayerControllers());
	Dispatch->TriggerWaveNow();
	PDTestWorldUtils::AdvanceTimers(World, 3.1f);
	TestEqual(TEXT("Now 명령도 레이드 시작 확정 전에 바로 파견"), Dispatch->GetDispatchedTotal(), BeforeDev + 1 + NowWave);
	Dispatch->StopSchedule(true);
	World.SetGameState(nullptr);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDZombieThrowTest,
	"PADO.AI.Zombie.Throw",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDZombieThrowTest::RunTest(const FString& Parameters)
{
	using namespace PDZombieTests;

	// 포물선: 정해진 속도로 던져 같은 높이·높은 곳(지붕)의 표적 위치를 지난다. 너무 멀면 닿지 않는다.
	const FVector Start(0.0f, 0.0f, 100.0f);
	const float Gravity = -980.0f;
	FVector Velocity = FVector::ZeroVector;
	auto HeightAt = [&Start, &Velocity, Gravity](const FVector& End)
	{
		const float Time = FVector::Dist2D(Start, End) / Velocity.Size2D();
		return Start.Z + Velocity.Z * Time + 0.5f * Gravity * Time * Time;
	};
	const FVector Level(1000.0f, 0.0f, 100.0f);
	TestTrue(TEXT("같은 높이 10m에 닿는 포물선"), APDZombie::ComputeThrowVelocity(Start, Level, 1800.0f, Gravity, Velocity));
	TestTrue(TEXT("던지는 속도는 지정한 속도"), FMath::IsNearlyEqual(static_cast<float>(Velocity.Size()), 1800.0f, 1.0f));
	TestTrue(TEXT("같은 높이 표적 위치를 지남"), FMath::IsNearlyEqual(static_cast<float>(HeightAt(Level)), 100.0f, 2.0f));
	const FVector Roof(1000.0f, 0.0f, 500.0f);
	TestTrue(TEXT("4m 높은 지붕에 닿는 포물선"), APDZombie::ComputeThrowVelocity(Start, Roof, 1800.0f, Gravity, Velocity));
	TestTrue(TEXT("지붕 위 표적 위치를 지남"), FMath::IsNearlyEqual(static_cast<float>(HeightAt(Roof)), 500.0f, 2.0f));
	TestFalse(TEXT("속도로 닿지 않는 거리는 던지지 않음"), APDZombie::ComputeThrowVelocity(Start, FVector(5000.0f, 0.0f, 100.0f), 1800.0f, Gravity, Velocity));

	// 던지기 동작은 느리게 늘이지 않는다: 손 놓는 순간이 준비 끝에 오도록 늦게 시작해 원래 속도로 재생한다.
	float Delay = -1.0f;
	float MontageStart = -1.0f;
	APDZombie::ComputeThrowMontageStart(1.0f, 0.4f, 0.0f, Delay, MontageStart);
	TestTrue(TEXT("준비 1초·손 놓기 0.4초면 0.6초 뒤 처음부터"), FMath::IsNearlyEqual(Delay, 0.6f, 0.001f) && MontageStart == 0.0f);
	APDZombie::ComputeThrowMontageStart(1.0f, 0.4f, 0.8f, Delay, MontageStart);
	TestTrue(TEXT("늦게 받으면 지난 만큼 건너뛰어 바로 재생"), Delay == 0.0f && FMath::IsNearlyEqual(MontageStart, 0.2f, 0.001f));
	APDZombie::ComputeThrowMontageStart(0.3f, 0.4f, 0.0f, Delay, MontageStart);
	TestTrue(TEXT("준비가 더 짧으면 앞부분을 건너뜀"), Delay == 0.0f && FMath::IsNearlyEqual(MontageStart, 0.1f, 0.001f));
	APDZombie::ComputeThrowMontageStart(1.0f, 0.4f, 1.3f, Delay, MontageStart);
	TestTrue(TEXT("후딜에 처음 받으면 손 놓은 뒤 위치"), Delay == 0.0f && FMath::IsNearlyEqual(MontageStart, 0.7f, 0.001f));

	// 회전 동작 고르기: 도는 방향이 같은 동작 중 각도가 가장 가까운 것. 순서는 좌 45·우 45·좌 90·우 90·좌 180·우 180.
	const TArray<float> TurnAngles = {-45.0f, 45.0f, -90.0f, 90.0f, -180.0f, 180.0f};
	TestEqual(TEXT("오른쪽 88°는 우 90 동작"), APDZombie::PickTurnAnim(TurnAngles, 88.0f), 3);
	TestEqual(TEXT("왼쪽 85°는 좌 90 동작"), APDZombie::PickTurnAnim(TurnAngles, -85.0f), 2);
	TestEqual(TEXT("오른쪽 50°는 우 45 동작"), APDZombie::PickTurnAnim(TurnAngles, 50.0f), 1);
	TestEqual(TEXT("왼쪽 170°는 좌 180 동작"), APDZombie::PickTurnAnim(TurnAngles, -170.0f), 4);
	TestEqual(TEXT("같은 방향 동작이 없으면 없음"), APDZombie::PickTurnAnim({-45.0f, -90.0f}, 60.0f), static_cast<int32>(INDEX_NONE));

	FWorldScope Scope;
	if (!TestNotNull(TEXT("테스트 World"), Scope.World)) return false;
	UWorld& World = *Scope.World;
	APDZombie* Zombie = SpawnZombie(World, FVector(0.0f, 0.0f, 100.0f), 150.0f);
	ATPSCharacterBase* Player = SpawnPlayer(World, FVector(1000.0f, 0.0f, 100.0f));
	TestFalse(TEXT("회전 동작이 없으면 일정 속도 회전을 쓰게 false"), Zombie->StartTurn(FVector::RightVector) || Zombie->IsTurning());
	if (!TestNotNull(TEXT("좀비"), Zombie) || !TestNotNull(TEXT("플레이어"), Player)) return false;
	UPDZombieStatsData& Stats = const_cast<UPDZombieStatsData&>(Zombie->GetStats());
	TestFalse(TEXT("일반 좀비 수치 기본은 던지지 않음"), GetDefault<UPDZombieStatsData>()->bCanThrow);
	TestFalse(TEXT("던지기를 끄면 던지지 않음"), Zombie->CanStartThrow(Player));
	Stats.bCanThrow = true;

	// 던질 조건: 최대 거리 안에서, 같은 높이면 최소 거리 밖, 근접이 안 닿는 높이면 가까워도.
	TestTrue(TEXT("10m 같은 높이 표적에게 던짐"), Zombie->CanStartThrow(Player));
	Player->SetActorLocation(FVector(300.0f, 0.0f, 100.0f));
	TestFalse(TEXT("가까운 같은 높이 표적에게는 던지지 않음(근접 공격)"), Zombie->CanStartThrow(Player));
	Player->SetActorLocation(FVector(300.0f, 0.0f, 100.0f + Stats.MaxAttackHeightDifference + 200.0f));
	TestTrue(TEXT("가까워도 못 닿는 높이면 던짐"), Zombie->CanStartThrow(Player));
	TestTrue(TEXT("못 닿는 높이의 보이는 표적은 자리를 지키며 던짐"), Zombie->ShouldHoldToThrow(Player));
	Player->SetActorLocation(FVector(1000.0f, 0.0f, 100.0f));
	TestFalse(TEXT("같은 높이의 표적은 고지대 전용 원호 이동 대상이 아님"), Zombie->ShouldHoldToThrow(Player));
	Player->SetActorLocation(FVector(Stats.ThrowMaxRange + 500.0f, 0.0f, 100.0f));
	TestFalse(TEXT("최대 거리 밖은 던지지 않음"), Zombie->CanStartThrow(Player));

	// 던지기: 서서 준비 → 손을 놓는 순간 돌 하나 → 후딜 → 재사용 대기.
	Player->SetActorLocation(FVector(1000.0f, 0.0f, 100.0f));
	AActor* Cover = World.SpawnActor<AActor>();
	if (!TestNotNull(TEXT("투척 시야를 가리는 엄폐물"), Cover)) return false;
	UBoxComponent* CoverBox = NewObject<UBoxComponent>(Cover);
	Cover->SetRootComponent(CoverBox);
	CoverBox->InitBoxExtent(FVector(20.0f, 80.0f, 150.0f));
	CoverBox->SetWorldLocation(FVector(500.0f, 0.0f, 150.0f));
	CoverBox->SetCollisionObjectType(ECC_WorldStatic);
	CoverBox->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	CoverBox->SetCollisionResponseToAllChannels(ECR_Block);
	CoverBox->RegisterComponent();
	TestTrue(TEXT("엄폐물이 있어도 거리는 사거리 안"), Zombie->IsInThrowRange(Player, Zombie->GetActorLocation()));
	TestFalse(TEXT("엄폐물 뒤 현재 위치에서는 투척 불가"), Zombie->CanThrowAt(Player));
	TestFalse(TEXT("엄폐물 뒤 예정 위치도 제외"), Zombie->CanThrowFrom(Player, FVector(0.0f, 40.0f, 100.0f)));
	TestTrue(TEXT("엄폐물 옆에서 표적까지 열린 위치는 사용 가능"), Zombie->CanThrowFrom(Player, FVector(0.0f, 350.0f, 100.0f)));
	Cover->Destroy();

	auto CountProjectiles = [&World]()
	{
		int32 Count = 0;
		for (TActorIterator<APDZombieProjectile> It(&World); It; ++It) ++Count;
		return Count;
	};
	TestTrue(TEXT("던지기 시작"), Zombie->StartThrow(Player));
	TestTrue(TEXT("던지기 준비 상태를 복제 상태에 표시"),
		Zombie->GetAttackState().bThrow && Zombie->GetAttackState().Phase == EPDZombieAttackPhase::Windup);
	TestEqual(TEXT("던지는 동안은 서 있음"), Zombie->GetCharacterMovement()->MaxWalkSpeed, 0.0f);
	TestEqual(TEXT("준비 중에는 아직 돌 없음"), CountProjectiles(), 0);
	Zombie->FinishWindup();
	TestEqual(TEXT("손을 놓는 순간 돌 하나"), CountProjectiles(), 1);
	TestEqual(TEXT("던지는 순간에는 피해 없음"), GetHealth(*Player), 100.0f);
	TestTrue(TEXT("던진 뒤 후딜"), Zombie->GetAttackState().Phase == EPDZombieAttackPhase::Recovery);
	Zombie->FinishRecovery();
	TestTrue(TEXT("후딜이 끝나면 다시 움직임"), Zombie->GetCharacterMovement()->MaxWalkSpeed > 0.0f);
	TestTrue(TEXT("재사용 대기 중에는 던지지 않음"), Zombie->CanThrowAt(Player) && !Zombie->CanStartThrow(Player));
	Zombie->NextThrowTime = 0.0f;
	TestTrue(TEXT("대기가 끝나면 다시 던짐"), Zombie->CanStartThrow(Player));

	// 돌: 맞은 플레이어에게 한 번 피해(관통력 2 → 조끼 3등급은 절반), 좀비는 맞지 않는다.
	APDZombieProjectile* Rock = nullptr;
	for (TActorIterator<APDZombieProjectile> It(&World); It; ++It) Rock = *It;
	if (!TestNotNull(TEXT("던진 돌"), Rock)) return false;
	Rock->HandleHit(nullptr, Player, nullptr, FVector::ZeroVector, FHitResult());
	TestEqual(TEXT("돌에 맞으면 투척 피해"), GetHealth(*Player), 100.0f - Stats.ThrowDamage);
	Rock->HandleHit(nullptr, Player, nullptr, FVector::ZeroVector, FHitResult());
	TestEqual(TEXT("돌 하나는 한 번만 피해"), GetHealth(*Player), 100.0f - Stats.ThrowDamage);
	UAbilitySystemComponent* PlayerASC = Player->GetPlayerState() ? Player->GetPlayerState()->FindComponentByClass<UAbilitySystemComponent>() : nullptr;
	APDZombieProjectile* Second = World.SpawnActor<APDZombieProjectile>();
	if (!TestNotNull(TEXT("플레이어 ASC"), PlayerASC) || !TestNotNull(TEXT("두 번째 돌"), Second)) return false;
	PlayerASC->SetNumericAttributeBase(UPDCombatAttributeSet::GetBodyArmorGradeAttribute(), 3.0f);
	Second->Launch(*Zombie, FVector(100.0f, 0.0f, 0.0f), Stats.ThrowDamage, Stats.ThrowPenetration);
	Second->HandleHit(nullptr, Player, nullptr, FVector::ZeroVector, FHitResult());
	TestEqual(TEXT("조끼 3등급은 투척 피해 절반"), GetHealth(*Player), 100.0f - Stats.ThrowDamage * 1.5f);

	// 걸으며 던지기: 서 있던 좀비는 허용해도 서서 던지고, 몸은 가는 방향에서 표적 쪽으로 정해진 각도까지만 돈다.
	TestFalse(TEXT("서 있으면 걸으며 던지지 않음"), Zombie->ShouldThrowWhileMoving());
	TestEqual(TEXT("표적이 옆(90°)이면 35°까지만 돎"), APDZombie::ComputeWalkingThrowYaw(0.0f, 90.0f, 35.0f), 35.0f, 0.01f);
	TestEqual(TEXT("제한 안쪽이면 표적을 바로 봄"), APDZombie::ComputeWalkingThrowYaw(0.0f, -20.0f, 35.0f), -20.0f, 0.01f);
	TestEqual(TEXT("180° 경계를 넘어도 가까운 쪽으로 돎"), APDZombie::ComputeWalkingThrowYaw(170.0f, -170.0f, 35.0f), -170.0f, 0.01f);
	TestEqual(TEXT("0°면 가는 방향 그대로"), APDZombie::ComputeWalkingThrowYaw(40.0f, 120.0f, 0.0f), 40.0f, 0.01f);
	return true;
}

#endif
