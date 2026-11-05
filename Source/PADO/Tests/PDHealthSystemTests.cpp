#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"

#include "AbilitySystemComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/CapsuleComponent.h"
#include "Components/BoxComponent.h"
#include "GameFramework/PlayerController.h"
#include "TPSCharacterMovementComponent.h"
#include "TPSAnimInstance.h"
#include "PADO/AbilitySystem/Component/PDAbilitySystemComponent.h"
#include "PADO/AbilitySystem/Component/PDKnockbackComponent.h"
#include "PADO/AbilitySystem/Definition/PDSingleActionDefinition.h"
#include "PADO/AbilitySystem/Targeting/PDSelfTargeting.h"
#include "PADO/Item/Fragment/PDConsumeMagazineAmmoFragment.h"
#include "PADO/Item/Component/PDWeaponMagazineComponent.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameplayEffect.h"
#include "PADO/AbilitySystem/Attribute/PDHealthAttributeSet.h"
#include "PADO/AbilitySystem/Attribute/PDMovementAttributeSet.h"
#include "PADO/AbilitySystem/Effect/PDGE_Damage.h"
#include "PADO/AbilitySystem/Effect/PDGE_MoveSpeedMultiplier.h"
#include "PADO/AbilitySystem/Tag/PDAbilityGameplayTags.h"
#include "PADO/Character/PDHealthComponent.h"
#include "TPSCharacterBase.h"
#include "PADO/Character/PDPlayerState.h"
#include "PADO/Interaction/Component/PDInteractionComponent.h"
#include "PADO/Item/Component/PDHeldItemComponent.h"
#include "PADO/Tests/PDCharacterTestUtils.h"
#include "PADO/Tests/PDItemTestUtils.h"
#include "PADO/Tests/PDTestWorldUtils.h"
#include "TimerManager.h"

namespace PDHealthSystemTests
{
	/** 무기 Fragment처럼 Source ASC가 Target ASC에 피해 GE를 적용한다. */
	void ApplyDamage(UAbilitySystemComponent& Source, UAbilitySystemComponent& Target, float Amount)
	{
		const FGameplayEffectSpecHandle Spec = Source.MakeOutgoingSpec(
			UPDGE_Damage::StaticClass(),
			1.0f,
			Source.MakeEffectContext());
		Spec.Data->SetSetByCallerMagnitude(TAG_PD_Data_Damage, Amount);
		Source.ApplyGameplayEffectSpecToTarget(*Spec.Data.Get(), &Target);
	}

	float GetHealth(const UAbilitySystemComponent& AbilitySystem)
	{
		return AbilitySystem.GetNumericAttribute(UPDHealthAttributeSet::GetHealthAttribute());
	}

    /** 시험용 빈사 예산이다. 기본 30초는 체력 60 / 초당 2다. */
    void SetDownedDuration(UPDHealthComponent& Health, float Seconds)
    {
        FindFProperty<FBoolProperty>(UPDHealthComponent::StaticClass(), TEXT("bCanBeDowned"))
            ->SetPropertyValue_InContainer(&Health, Seconds > 0.0f);
        FindFProperty<FFloatProperty>(UPDHealthComponent::StaticClass(), TEXT("MaxDownedHealth"))
            ->SetPropertyValue_InContainer(&Health, Seconds * 2.0f);
    }

	using PDTestWorldUtils::AdvanceTimers;

	struct FHealthRig
	{
		UWorld* World = nullptr;

		bool SetUp()
		{
			FWorldContext* WorldContext = nullptr;
			World = PDTestWorldUtils::CreateInitializedTestWorld(WorldContext);
			return World != nullptr;
		}

		void TearDown()
		{
			PDTestWorldUtils::DestroyTestWorld(World);
			World = nullptr;
		}

		/** 실제 게임처럼 ASC는 PlayerState가 갖고, 체력도 거기에 있다. */
		ATPSCharacterBase* SpawnPlayer(const FVector& Location) const
		{
			return PDCharacterTestUtils::SpawnPlayerCharacter(World, Location);
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPDHealthDamageBetweenPlayersTest,
	"PADO.Health.Damage.BetweenPlayers",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDHealthDamageBetweenPlayersTest::RunTest(const FString& Parameters)
{
	using namespace PDHealthSystemTests;
	FHealthRig Rig;
	if (!TestTrue(TEXT("테스트 World를 만든다."), Rig.SetUp()))
	{
		return false;
	}

	ATPSCharacterBase* First = Rig.SpawnPlayer(FVector(0.0f, 0.0f, 100.0f));
	ATPSCharacterBase* Second = Rig.SpawnPlayer(FVector(300.0f, 0.0f, 100.0f));
	UAbilitySystemComponent* FirstAbilitySystem = First ? First->GetAbilitySystemComponent() : nullptr;
	UAbilitySystemComponent* SecondAbilitySystem = Second ? Second->GetAbilitySystemComponent() : nullptr;
	if (TestNotNull(TEXT("첫 번째 플레이어의 ASC가 있다."), FirstAbilitySystem) &&
		TestNotNull(TEXT("두 번째 플레이어의 ASC가 있다."), SecondAbilitySystem))
	{
		TestEqual(TEXT("최대 체력 기본값은 100이다."),
			FirstAbilitySystem->GetNumericAttribute(UPDHealthAttributeSet::GetMaxHealthAttribute()),
			100.0f);
		TestEqual(TEXT("처음에는 체력이 가득 차 있다."), GetHealth(*FirstAbilitySystem), 100.0f);

		ApplyDamage(*FirstAbilitySystem, *SecondAbilitySystem, 30.0f);
		TestEqual(TEXT("아군에게도 피해가 들어간다."), GetHealth(*SecondAbilitySystem), 70.0f);
		TestEqual(TEXT("피해를 준 쪽 체력은 그대로다."), GetHealth(*FirstAbilitySystem), 100.0f);

		ApplyDamage(*FirstAbilitySystem, *FirstAbilitySystem, 5.0f);
		TestEqual(TEXT("자기 자신에게도 피해가 들어간다."), GetHealth(*FirstAbilitySystem), 95.0f);

		ApplyDamage(*FirstAbilitySystem, *SecondAbilitySystem, 500.0f);
		TestEqual(TEXT("체력은 0 아래로 내려가지 않는다."), GetHealth(*SecondAbilitySystem), 0.0f);
		TestTrue(TEXT("체력이 0이 되면 사망한다(빈사 시간 0)."), Second->IsDead());
		TestTrue(TEXT("피해를 준 쪽은 살아 있다."), First->IsAlive());
	}

	Rig.TearDown();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPDHealthLocalScreenFlashTest,
	"PADO.Health.Damage.LocalScreenFlash",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDHealthLocalScreenFlashTest::RunTest(const FString& Parameters)
{
	using namespace PDHealthSystemTests;
	FHealthRig Rig;
	if (!TestTrue(TEXT("테스트 World를 만든다."), Rig.SetUp()))
	{
		return false;
	}

	ATPSCharacterBase* Victim = Rig.SpawnPlayer(FVector(0.0f, 0.0f, 100.0f));
	ATPSCharacterBase* Uncontrolled = Rig.SpawnPlayer(FVector(300.0f, 0.0f, 100.0f));
	APlayerController* Controller = Rig.World->SpawnActor<APlayerController>();
	if (!TestNotNull(TEXT("맞는 플레이어가 있다."), Victim) ||
		!TestNotNull(TEXT("조종하지 않는 몸이 있다."), Uncontrolled) ||
		!TestNotNull(TEXT("컨트롤러가 있다."), Controller))
	{
		Rig.TearDown();
		return false;
	}

	SetDownedDuration(*Victim->GetHealthComponent(), 30.0f);
	Controller->SetAsLocalPlayerController();
	Controller->Possess(Victim);
	APlayerCameraManager* Camera = Controller->PlayerCameraManager;
	UAbilitySystemComponent* VictimAbilitySystem = Victim->GetAbilitySystemComponent();
	UAbilitySystemComponent* OtherAbilitySystem = Uncontrolled->GetAbilitySystemComponent();
	if (!TestNotNull(TEXT("로컬 컨트롤러에 카메라 매니저가 있다."), Camera))
	{
		Rig.TearDown();
		return false;
	}

	TestFalse(TEXT("맞기 전에는 화면을 덮지 않는다."), Camera->bEnableFading);
	++GFrameCounter;
	ApplyDamage(*OtherAbilitySystem, *VictimAbilitySystem, 10.0f);
	TestTrue(TEXT("맞으면 화면을 덮기 시작한다."), Camera->bEnableFading);
	TestEqual(TEXT("붉은색으로 덮는다."), Camera->FadeColor, FLinearColor(1.0f, 0.0f, 0.0f));
	TestTrue(TEXT("진하게 시작해 투명하게 돌아온다."),
		Camera->FadeAlpha.X > 0.0f && Camera->FadeAlpha.Y == 0.0f);

	// 샷건 펠릿처럼 같은 프레임에 또 맞으면 다시 보내지 않는다.
	Camera->StopCameraFade();
	ApplyDamage(*OtherAbilitySystem, *VictimAbilitySystem, 10.0f);
	TestFalse(TEXT("같은 프레임의 다음 피격은 다시 덮지 않는다."), Camera->bEnableFading);
	++GFrameCounter;
	ApplyDamage(*OtherAbilitySystem, *VictimAbilitySystem, 10.0f);
	TestTrue(TEXT("다음 프레임의 피격은 다시 덮는다."), Camera->bEnableFading);

	++GFrameCounter;
	ApplyDamage(*OtherAbilitySystem, *VictimAbilitySystem, 100.0f);
	TestTrue(TEXT("체력 0에서 빈사가 된다."), Victim->GetHealthComponent()->IsDowned());
	Camera->StopCameraFade();
	++GFrameCounter;
	ApplyDamage(*OtherAbilitySystem, *VictimAbilitySystem, 10.0f);
	TestTrue(TEXT("빈사 중에 맞아도 덮는다."), Camera->bEnableFading);

	// 조종하는 로컬 플레이어가 없는 몸은 화면이 없다.
	Camera->StopCameraFade();
	++GFrameCounter;
	ApplyDamage(*VictimAbilitySystem, *OtherAbilitySystem, 10.0f);
	TestEqual(TEXT("조종하지 않는 몸도 피해는 받는다."), GetHealth(*OtherAbilitySystem), 90.0f);
	TestFalse(TEXT("다른 몸이 맞으면 내 화면은 덮지 않는다."), Camera->bEnableFading);

	Rig.TearDown();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPDHealthDeathTest,
	"PADO.Health.LifeState.Death",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDHealthDeathTest::RunTest(const FString& Parameters)
{
	using namespace PDHealthSystemTests;
	FHealthRig Rig;
	if (!TestTrue(TEXT("테스트 World를 만든다."), Rig.SetUp()))
	{
		return false;
	}

	ATPSCharacterBase* Victim = Rig.SpawnPlayer(FVector(0.0f, 0.0f, 100.0f));
	ATPSCharacterBase* Attacker = Rig.SpawnPlayer(FVector(300.0f, 0.0f, 100.0f));
	UPDItemDefinition* Definition =
		PDItemTestUtils::MakeHeldItemDefinition(GetTransientPackage(), 5);
	APDWorldItemActor* Weapon = PDItemTestUtils::SpawnHeldItem(*Rig.World, *Definition);
	APDWorldItemActor* GroundItem = PDItemTestUtils::SpawnHeldItem(*Rig.World, *Definition);
	UAbilitySystemComponent* VictimAbilitySystem = Victim ? Victim->GetAbilitySystemComponent() : nullptr;
	UAbilitySystemComponent* AttackerAbilitySystem = Attacker ? Attacker->GetAbilitySystemComponent() : nullptr;
	if (TestNotNull(TEXT("맞는 쪽 ASC가 있다."), VictimAbilitySystem) &&
		TestNotNull(TEXT("때리는 쪽 ASC가 있다."), AttackerAbilitySystem) &&
		TestNotNull(TEXT("무기를 준비한다."), Weapon) &&
		TestNotNull(TEXT("바닥 아이템을 준비한다."), GroundItem) &&
		TestTrue(TEXT("손 소켓을 구성한다."), PDCharacterTestUtils::ConfigureHolderSocket(Victim)) &&
		TestTrue(TEXT("무기를 든다."), Victim->GetHeldItemComponent()->TryPickUp(Weapon)))
	{
		ApplyDamage(*AttackerAbilitySystem, *VictimAbilitySystem, 100.0f);
		TestEqual(TEXT("체력이 0이 되면 빈사 없이 사망한다."),
			static_cast<int32>(Victim->GetHealthComponent()->GetLifeState()),
			static_cast<int32>(EPDLifeState::Dead));
		TestTrue(TEXT("사망 태그가 붙는다."),
			VictimAbilitySystem->HasMatchingGameplayTag(TAG_PD_State_Dead));
		TestTrue(TEXT("죽으면 손을 쓸 수 없다."),
			VictimAbilitySystem->HasMatchingGameplayTag(TAG_PD_State_HandsBlocked));
		TestFalse(TEXT("빈사를 거치지 않았다."),
			VictimAbilitySystem->HasMatchingGameplayTag(TAG_PD_State_Downed));

		TestNull(TEXT("들고 있던 아이템을 떨어뜨린다."), Victim->GetHeldItemComponent()->GetHeldItem());
		TestTrue(TEXT("떨어진 아이템은 바닥 상태다."),
			Weapon->GetItemState() != EPDWorldItemState::Held);
		TestEqual(TEXT("죽은 몸은 걷지 않는다."),
			static_cast<int32>(Victim->GetCharacterMovement()->MovementMode.GetValue()),
			static_cast<int32>(MOVE_None));
		TestEqual(TEXT("죽은 몸의 캡슐은 충돌하지 않는다."),
			static_cast<int32>(Victim->GetCapsuleComponent()->GetCollisionEnabled()),
			static_cast<int32>(ECollisionEnabled::NoCollision));

		ApplyDamage(*AttackerAbilitySystem, *VictimAbilitySystem, 10.0f);
		TestEqual(TEXT("죽은 몸은 더 다치지 않는다."), GetHealth(*VictimAbilitySystem), 0.0f);
		TestTrue(TEXT("죽은 몸은 계속 사망 상태다."), Victim->IsDead());

		TestFalse(TEXT("죽은 몸은 아이템을 줍지 않는다."),
			Victim->GetInteractionComponent()->InteractWithTarget(GroundItem, nullptr));
	}

	Rig.TearDown();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPDHealthDownedTest,
	"PADO.Health.LifeState.Downed",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDHealthDownedTest::RunTest(const FString& Parameters)
{
	using namespace PDHealthSystemTests;
	FHealthRig Rig;
	if (!TestTrue(TEXT("테스트 World를 만든다."), Rig.SetUp()))
	{
		return false;
	}

	ATPSCharacterBase* Attacker = Rig.SpawnPlayer(FVector(0.0f, 0.0f, 100.0f));
	ATPSCharacterBase* FinishedOff = Rig.SpawnPlayer(FVector(300.0f, 0.0f, 100.0f));
	ATPSCharacterBase* BledOut = Rig.SpawnPlayer(FVector(600.0f, 0.0f, 100.0f));
	ATPSCharacterBase* Revived = Rig.SpawnPlayer(FVector(900.0f, 0.0f, 100.0f));
	UAbilitySystemComponent* AttackerAbilitySystem =
		Attacker ? Attacker->GetAbilitySystemComponent() : nullptr;
	if (TestNotNull(TEXT("때리는 쪽 ASC가 있다."), AttackerAbilitySystem) &&
		TestNotNull(TEXT("확인 사살할 대상을 준비한다."), FinishedOff) &&
		TestNotNull(TEXT("시간이 지나 죽을 대상을 준비한다."), BledOut) &&
		TestNotNull(TEXT("살릴 대상을 준비한다."), Revived))
	{
		for (ATPSCharacterBase* Target : { FinishedOff, BledOut, Revived })
		{
			SetDownedDuration(*Target->GetHealthComponent(), 5.0f);
			ApplyDamage(*AttackerAbilitySystem, *Target->GetAbilitySystemComponent(), 100.0f);
		}

		UAbilitySystemComponent* DownedAbilitySystem = FinishedOff->GetAbilitySystemComponent();
		TestEqual(TEXT("빈사 시간이 있으면 체력 0에서 빈사가 된다."),
			static_cast<int32>(FinishedOff->GetHealthComponent()->GetLifeState()),
			static_cast<int32>(EPDLifeState::Downed));
		TestTrue(TEXT("빈사 태그가 붙는다."),
			DownedAbilitySystem->HasMatchingGameplayTag(TAG_PD_State_Downed));
		TestTrue(TEXT("빈사 중에는 손을 쓸 수 없다."),
			DownedAbilitySystem->HasMatchingGameplayTag(TAG_PD_State_HandsBlocked));
		TestFalse(TEXT("빈사는 살아 있는 상태가 아니다."), FinishedOff->IsAlive());
		TestFalse(TEXT("빈사는 사망이 아니다."), FinishedOff->IsDead());

		ApplyDamage(*AttackerAbilitySystem, *DownedAbilitySystem, 10.0f);
		TestTrue(TEXT("추가 피해로 빈사 체력이 0이 되면 사망한다."), FinishedOff->IsDead());
		TestFalse(TEXT("사망하면 빈사 태그를 뗀다."),
			DownedAbilitySystem->HasMatchingGameplayTag(TAG_PD_State_Downed));

		TestTrue(TEXT("빈사인 몸은 살릴 수 있다."), Revived->GetHealthComponent()->Revive());
		TestTrue(TEXT("살리면 살아 있는 상태로 돌아온다."), Revived->IsAlive());
		TestEqual(TEXT("살아날 때 체력 30을 채운다."),
			GetHealth(*Revived->GetAbilitySystemComponent()),
			30.0f);
		TestFalse(TEXT("살아나면 손을 다시 쓸 수 있다."),
			Revived->GetAbilitySystemComponent()->HasMatchingGameplayTag(TAG_PD_State_HandsBlocked));
		TestFalse(TEXT("살아 있는 몸은 다시 살리지 않는다."), Revived->GetHealthComponent()->Revive());

		AdvanceTimers(*Rig.World, 6.0f);
		TestTrue(TEXT("빈사 시간이 지나면 사망한다."), BledOut->IsDead());
		TestTrue(TEXT("살아난 몸은 빈사 시간이 지나도 죽지 않는다."), Revived->IsAlive());
	}

	Rig.TearDown();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPDHealthKillTest,
	"PADO.Health.LifeState.Kill",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDHealthKillTest::RunTest(const FString& Parameters)
{
	using namespace PDHealthSystemTests;
	FHealthRig Rig;
	if (!TestTrue(TEXT("테스트 World를 만든다."), Rig.SetUp()))
	{
		return false;
	}

	ATPSCharacterBase* Healthy = Rig.SpawnPlayer(FVector(0.0f, 0.0f, 100.0f));
	ATPSCharacterBase* Downed = Rig.SpawnPlayer(FVector(300.0f, 0.0f, 100.0f));
	if (TestNotNull(TEXT("살아 있는 대상을 준비한다."), Healthy) &&
		TestNotNull(TEXT("빈사가 될 대상을 준비한다."), Downed))
	{
		// 빈사를 켜 두어도 바로 사망한다. 타고 있던 탈것이 파괴될 때가 이 경우다.
		SetDownedDuration(*Healthy->GetHealthComponent(), 5.0f);
		TestTrue(TEXT("살아 있는 몸을 바로 사망시킨다."),
			Healthy->GetHealthComponent()->Kill(nullptr, nullptr));
		TestTrue(TEXT("빈사를 거치지 않는다."), Healthy->IsDead());
		TestEqual(TEXT("체력도 0이 된다."), GetHealth(*Healthy->GetAbilitySystemComponent()), 0.0f);
		TestFalse(TEXT("이미 죽은 몸은 다시 사망시키지 않는다."),
			Healthy->GetHealthComponent()->Kill(nullptr, nullptr));

		SetDownedDuration(*Downed->GetHealthComponent(), 5.0f);
		ApplyDamage(*Downed->GetAbilitySystemComponent(), *Downed->GetAbilitySystemComponent(), 100.0f);
		TestTrue(TEXT("빈사인 몸도 사망시킨다."), Downed->GetHealthComponent()->Kill(nullptr, nullptr));
		TestTrue(TEXT("빈사에서 사망으로 넘어간다."), Downed->IsDead());
	}

	Rig.TearDown();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPDHealthTagsClearedWhenBodyRemovedTest,
	"PADO.Health.LifeState.TagsClearedWhenBodyRemoved",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDHealthTagsClearedWhenBodyRemovedTest::RunTest(const FString& Parameters)
{
	using namespace PDHealthSystemTests;
	FHealthRig Rig;
	if (!TestTrue(TEXT("테스트 World를 만든다."), Rig.SetUp()))
	{
		return false;
	}

	ATPSCharacterBase* Victim = Rig.SpawnPlayer(FVector(0.0f, 0.0f, 100.0f));
	UAbilitySystemComponent* AbilitySystem = Victim ? Victim->GetAbilitySystemComponent() : nullptr;
	if (TestNotNull(TEXT("플레이어 ASC가 있다."), AbilitySystem) &&
		TestTrue(TEXT("손 소켓을 구성한다."), PDCharacterTestUtils::ConfigureHolderSocket(Victim)))
	{
		// 몸의 EndPlay는 BeginPlay를 거친 액터에서만 돈다.
		Victim->DispatchBeginPlay();
		ApplyDamage(*AbilitySystem, *AbilitySystem, 100.0f);
		TestTrue(TEXT("사망 태그가 붙는다."), AbilitySystem->HasMatchingGameplayTag(TAG_PD_State_Dead));

		// ASC는 PlayerState에 있어 몸이 사라져도 남는다. 다음 몸이 죽은 상태로 시작하면 안 된다.
		Victim->Destroy();
		TestFalse(TEXT("몸이 사라지면 사망 태그를 뗀다."),
			AbilitySystem->HasMatchingGameplayTag(TAG_PD_State_Dead));
		TestFalse(TEXT("몸이 사라지면 손 사용 불가 태그도 뗀다."),
			AbilitySystem->HasMatchingGameplayTag(TAG_PD_State_HandsBlocked));
	}

	Rig.TearDown();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPDHealthResetForRespawnTest,
	"PADO.Health.Respawn.ResetForRespawn",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDHealthResetForRespawnTest::RunTest(const FString& Parameters)
{
	using namespace PDHealthSystemTests;
	FHealthRig Rig;
	if (!TestTrue(TEXT("테스트 World를 만든다."), Rig.SetUp()))
	{
		return false;
	}

	ATPSCharacterBase* Player = Rig.SpawnPlayer(FVector(0.0f, 0.0f, 100.0f));
	APDPlayerState* PlayerState = Player ? Player->GetPlayerState<APDPlayerState>() : nullptr;
	UAbilitySystemComponent* AbilitySystem = Player ? Player->GetAbilitySystemComponent() : nullptr;
	if (TestNotNull(TEXT("PlayerState가 있다."), PlayerState) &&
		TestNotNull(TEXT("ASC가 있다."), AbilitySystem))
	{
		ApplyDamage(*AbilitySystem, *AbilitySystem, 60.0f);

		// 남이 걸어 준 무한 슬로우다.
		const FGameplayEffectSpecHandle Slow = AbilitySystem->MakeOutgoingSpec(
			UPDGE_MoveSpeedMultiplier::StaticClass(),
			1.0f,
			AbilitySystem->MakeEffectContext());
		Slow.Data->SetSetByCallerMagnitude(TAG_PD_Data_MoveSpeed_Multiplier, 0.5f);
		AbilitySystem->ApplyGameplayEffectSpecToSelf(*Slow.Data.Get());
		TestEqual(TEXT("슬로우가 걸린다."),
			AbilitySystem->GetNumericAttribute(UPDMovementAttributeSet::GetMoveSpeedAttribute()),
			250.0f);

		PlayerState->ResetForRespawn();
		TestEqual(TEXT("리셋하면 체력이 가득 찬다."), GetHealth(*AbilitySystem), 100.0f);
		TestEqual(TEXT("리셋하면 걸려 있던 효과가 모두 사라진다."),
			AbilitySystem->GetActiveEffects(FGameplayEffectQuery()).Num(),
			0);
		TestEqual(TEXT("슬로우가 풀려 이동 속도가 돌아온다."),
			AbilitySystem->GetNumericAttribute(UPDMovementAttributeSet::GetMoveSpeedAttribute()),
			500.0f);
	}

	Rig.TearDown();
	return true;
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDDownedMovementAndDamageTest,
    "PADO.Health.Downed.MovementAndDamage",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDDownedMovementAndDamageTest::RunTest(const FString& Parameters)
{
    using namespace PDHealthSystemTests;
    FHealthRig Rig;
    if (!Rig.SetUp()) return false;
    ATPSCharacterBase* Victim = Rig.SpawnPlayer(FVector(0, 0, 100));
    ATPSCharacterBase* Attacker = Rig.SpawnPlayer(FVector(150, 0, 100));
    UPDHealthComponent* Health = Victim->GetHealthComponent();
    SetDownedDuration(*Health, 30.0f);
    UPDSingleActionDefinition* Action = NewObject<UPDSingleActionDefinition>();
    Action->ActionTargeting = NewObject<UPDSelfTargeting>(Action);
    FPDActionHookStruct ConsumeHook;
    ConsumeHook.HookTag = TAG_PD_ActionHook_OnExecuteStart;
    ConsumeHook.Fragments.Add(NewObject<UPDConsumeMagazineAmmoFragment>(Action));
    Action->ActionHooks.Add(MoveTemp(ConsumeHook));
    UPDItemDefinition* Definition = PDItemTestUtils::MakeHeldItemDefinition(GetTransientPackage(), 5, Action);
    APDWorldItemActor* Weapon = PDItemTestUtils::SpawnHeldItem(*Rig.World, *Definition);
    TestTrue(TEXT("손 소켓을 구성한다."), PDCharacterTestUtils::ConfigureHolderSocket(Victim));
    TestTrue(TEXT("빈사 전에는 무기를 든다."), Victim->GetHeldItemComponent()->TryPickUp(Weapon));
    TestTrue(TEXT("활동 중에는 직접 사용 API도 발사한다."), Victim->GetHeldItemComponent()->PressHeldItemUse());
    Victim->GetHeldItemComponent()->ReleaseHeldItemUse();
    const int32 AmmoBeforeDowned = Weapon->GetMagazineComponent()->GetCurrentMagazineAmmo();
    Victim->GetCharacterMovement()->Velocity = FVector(500, 0, 0);
    ApplyDamage(*Attacker->GetAbilitySystemComponent(), *Victim->GetAbilitySystemComponent(), 100);
    TestTrue(TEXT("체력 0에서 빈사가 된다."), Health->IsDowned());
    TestEqual(TEXT("빈사 체력은 60으로 시작한다."), Health->GetDownedHealth(), 60.0f);
    TestTrue(TEXT("기존 속도가 사라진다."), Victim->GetVelocity().IsZero());
    TestEqual(TEXT("이동 모드를 끈다."), int32(Victim->GetCharacterMovement()->MovementMode.GetValue()), int32(MOVE_None));
    TestEqual(TEXT("최대 이동 속도도 0이다."), Victim->GetCharacterMovement()->GetMaxSpeed(), 0.0f);
    Victim->SetSprintIntent(true);
    Victim->SetAimIntent(true);
    Victim->Jump();
    TestFalse(TEXT("질주 의도를 켤 수 없다."), Victim->GetTPSMovement()->IsSprintingRequested());
    TestFalse(TEXT("조준 의도를 켤 수 없다."), Victim->GetTPSMovement()->IsAimingRequested());
    TestFalse(TEXT("점프 입력을 켤 수 없다."), Victim->bPressedJump);
    TestFalse(TEXT("사격을 시작하지 않는다."), Victim->StartAttacking());
    TestFalse(TEXT("직접 아이템 사용 API도 차단한다."), Victim->GetHeldItemComponent()->PressHeldItemUse());
    TestEqual(TEXT("빈사 중 발사로 탄약이 줄지 않는다."), Weapon->GetMagazineComponent()->GetCurrentMagazineAmmo(), AmmoBeforeDowned);
    FPDKnockbackRequest Knockback;
    Knockback.HorizontalSpeed = 500;
    TestFalse(TEXT("빈사 중 넉백도 제자리 정책을 유지한다."), Victim->FindComponentByClass<UPDKnockbackComponent>()->ApplyKnockback(Knockback));
    Victim->GetTPSMovement()->UpdateFromCompressedFlags(
        FSavedMove_Character::FLAG_JumpPressed | FSavedMove_Character::FLAG_Custom_1);
    TestFalse(TEXT("늦게 도착한 이동 패킷도 점프를 다시 켜지 않는다."), Victim->bPressedJump);
    TestFalse(TEXT("늦게 도착한 이동 패킷도 질주를 다시 켜지 않는다."), Victim->GetTPSMovement()->IsSprintingRequested());
    TestFalse(TEXT("빈사인 자신은 상호작용할 수 없다."), Victim->GetInteractionComponent()->TryInteract());

    APlayerController* Controller = Rig.World->SpawnActor<APlayerController>();
    Controller->SetAsLocalPlayerController();
    Controller->Possess(Victim);
    const FRotator BeforeLook = Controller->RotationInput;
    Victim->Look(FVector2D(10, 5));
    TestTrue(TEXT("빈사 중에도 카메라 회전 입력은 전달한다."), Controller->RotationInput != BeforeLook);

    UTPSAnimInstance* Anim = NewObject<UTPSAnimInstance>(Victim->GetMesh());
    Anim->NativeInitializeAnimation();
    Anim->NativeUpdateAnimation(0.016f);
    TestEqual(TEXT("ABP가 읽는 생명 상태를 갱신한다."), int32(Anim->LifeState), int32(EPDLifeState::Downed));
    TestEqual(TEXT("빈사 중에는 무기 IK 가중치가 0이다."), Anim->TPSLeftHandIKWeight, 0.0f);

    AdvanceTimers(*Rig.World, 5.0f);
    TestTrue(TEXT("5초 동안 빈사 체력 10이 감소한다."), FMath::IsNearlyEqual(Health->GetDownedHealth(), 50.0f, 0.01f));
    ApplyDamage(*Attacker->GetAbilitySystemComponent(), *Victim->GetAbilitySystemComponent(), 20);
    TestTrue(TEXT("추가 피해를 빈사 체력에 반영한다."), FMath::IsNearlyEqual(Health->GetDownedHealth(), 30.0f, 0.01f));
    TestTrue(TEXT("추가 피격 자체로 사망하지 않는다."), Health->IsDowned());
    AdvanceTimers(*Rig.World, 16.0f);
    TestTrue(TEXT("남은 빈사 체력이 소진되면 사망한다."), Health->IsDead());
    Rig.TearDown();
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDReviveInteractionTest,
    "PADO.Health.Revive.InteractionAndRelease",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDReviveInteractionTest::RunTest(const FString& Parameters)
{
    using namespace PDHealthSystemTests;
    FHealthRig Rig;
    if (!Rig.SetUp()) return false;
    ATPSCharacterBase* Source = Rig.SpawnPlayer(FVector(0, 0, 100));
    ATPSCharacterBase* Target = Rig.SpawnPlayer(FVector(150, 0, 100));
    ATPSCharacterBase* Other = Rig.SpawnPlayer(FVector(150, 150, 100));
    UPDHealthComponent* Health = Target->GetHealthComponent();
    SetDownedDuration(*Health, 30);
    ApplyDamage(*Source->GetAbilitySystemComponent(), *Target->GetAbilitySystemComponent(), 100);
    AdvanceTimers(*Rig.World, 10);
    const float Before = Health->GetDownedHealth();
    TestTrue(TEXT("Visibility를 무시하는 동료도 기본 상호작용의 주변 탐색으로 소생한다."),
        Source->GetInteractionComponent()->TryInteract());
    TestTrue(TEXT("대상이 소생 중 상태를 제공한다."), Health->IsBeingRevived());
    TestTrue(TEXT("사용자가 소생 중 상태를 제공한다."), Source->GetHealthComponent()->IsReviving());
    TestTrue(TEXT("기존 시간 행동 태그로 진행 표시와 동시 시작 차단을 공유한다."),
        Source->GetPDAbilitySystemComponent()->IsTimedActionActive());
    TestFalse(TEXT("같은 대상에게 두 사람이 동시에 소생하지 않는다."),
        Other->GetHealthComponent()->TryStartRevive(Target));
    AdvanceTimers(*Rig.World, 1);
    TestEqual(TEXT("소생 중 자연 감소가 멈춘다."), Health->GetDownedHealth(), Before);
    ApplyDamage(*Target->GetAbilitySystemComponent(), *Source->GetAbilitySystemComponent(), 5);
    TestTrue(TEXT("소생자 단순 피격은 소생을 중단하지 않는다."), Health->IsBeingRevived());
    ApplyDamage(*Source->GetAbilitySystemComponent(), *Target->GetAbilitySystemComponent(), 5);
    TestEqual(TEXT("소생 중에도 대상 공격 피해는 반영한다."), Health->GetDownedHealth(), Before - 5);
    Source->GetInteractionComponent()->ReleaseInteract();
    TestFalse(TEXT("상호작용 입력 해제로 소생을 중단한다."), Health->IsBeingRevived());
    TestFalse(TEXT("중단 시 시간 행동 표시를 제거한다."), Source->GetPDAbilitySystemComponent()->IsTimedActionActive());
    AdvanceTimers(*Rig.World, 1);
    TestTrue(TEXT("중단 시 자연 감소가 재개된다."),
        FMath::IsNearlyEqual(Health->GetDownedHealth(), Before - 7, 0.01f));

    TestTrue(TEXT("다시 상호작용하여 재시작한다."),
        Source->GetInteractionComponent()->InteractWithTarget(Target, nullptr));
    AdvanceTimers(*Rig.World, 3);
    TestTrue(TEXT("4초가 되기 전에는 아직 빈사다."), Health->IsDowned());
    AdvanceTimers(*Rig.World, 1.05f);
    TestTrue(TEXT("4초 유지하면 소생한다."), Target->IsAlive());
    TestEqual(TEXT("소생 체력은 30이다."), GetHealth(*Target->GetAbilitySystemComponent()), 30.0f);
    TestFalse(TEXT("완료 후 소생 중 상태가 사라진다."), Source->GetHealthComponent()->IsReviving());
    TestFalse(TEXT("소생 후 손 차단 태그가 사라진다."),
        Target->GetAbilitySystemComponent()->HasMatchingGameplayTag(TAG_PD_State_HandsBlocked));
    TestTrue(TEXT("소생 후 이동 모드가 복구된다."), Target->GetCharacterMovement()->MovementMode != MOVE_None);
    AdvanceTimers(*Rig.World, 35);
    TestTrue(TEXT("완료한 소생은 예전 빈사 타이머로 죽지 않는다."), Target->IsAlive());

    ApplyDamage(*Source->GetAbilitySystemComponent(), *Target->GetAbilitySystemComponent(), 30);
    TestTrue(TEXT("다시 빈사가 될 수 있다."), Health->IsDowned());
    TestTrue(TEXT("반복 소생 횟수 제한 없이 시작한다."), Source->GetHealthComponent()->TryStartRevive(Target));
    TestTrue(TEXT("UI 열기 등 기존 시간 행동 취소 경로가 소생도 취소한다."), Source->CancelTimedActions());
    TestFalse(TEXT("기존 취소 경로에서도 대상 감소 정지를 해제한다."), Health->IsBeingRevived());
    Rig.TearDown();
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDReviveAccessTest,
    "PADO.Health.Revive.RangeWallAndDeath",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDReviveAccessTest::RunTest(const FString& Parameters)
{
    using namespace PDHealthSystemTests;
    FHealthRig Rig;
    if (!Rig.SetUp()) return false;
    ATPSCharacterBase* Source = Rig.SpawnPlayer(FVector(0, 0, 100));
    ATPSCharacterBase* Target = Rig.SpawnPlayer(FVector(250, 0, 100));
    UPDHealthComponent* Health = Target->GetHealthComponent();
    SetDownedDuration(*Health, 30);
    ApplyDamage(*Source->GetAbilitySystemComponent(), *Target->GetAbilitySystemComponent(), 100);
    TestFalse(TEXT("2m 밖에서 소생을 시작하지 못한다."), Source->GetHealthComponent()->TryStartRevive(Target));
    Target->SetActorLocation(FVector(150, 0, 100));

    AActor* Wall = Rig.World->SpawnActor<AActor>();
    UBoxComponent* Box = NewObject<UBoxComponent>(Wall);
    Wall->SetRootComponent(Box);
    Box->SetBoxExtent(FVector(10, 100, 200));
    Box->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
    Box->SetCollisionResponseToAllChannels(ECR_Ignore);
    Box->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
    Box->RegisterComponent();
    Wall->SetActorLocation(FVector(75, 0, 100));
    TestFalse(TEXT("벽 너머 소생 시작을 거절한다."), Source->GetHealthComponent()->TryStartRevive(Target));
    Box->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    TestTrue(TEXT("벽이 없으면 소생을 시작한다."), Source->GetHealthComponent()->TryStartRevive(Target));
    Box->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
    AdvanceTimers(*Rig.World, 0.1f);
    TestFalse(TEXT("진행 중 벽으로 가려지면 중단한다."), Health->IsBeingRevived());
    Box->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    TestTrue(TEXT("다시 시작한다."), Source->GetHealthComponent()->TryStartRevive(Target));
    Source->SetActorLocation(FVector(-200, 0, 100));
    AdvanceTimers(*Rig.World, 0.1f);
    TestFalse(TEXT("진행 중 2m를 벗어나면 중단한다."), Health->IsBeingRevived());
    Source->SetActorLocation(FVector(0, 0, 100));
    TestTrue(TEXT("죽기 전 소생을 시작한다."), Source->GetHealthComponent()->TryStartRevive(Target));
    ApplyDamage(*Source->GetAbilitySystemComponent(), *Target->GetAbilitySystemComponent(), 60);
    TestTrue(TEXT("소생 중 빈사 체력이 0이 되면 사망한다."), Target->IsDead());
    TestFalse(TEXT("대상 사망 시 소생자를 즉시 해제한다."), Source->GetHealthComponent()->IsReviving());
    Rig.TearDown();
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDReviveSourceAndCleanupTest,
    "PADO.Health.Revive.SourceDownedAndCleanup",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDReviveSourceAndCleanupTest::RunTest(const FString& Parameters)
{
    using namespace PDHealthSystemTests;
    FHealthRig Rig;
    if (!Rig.SetUp()) return false;
    ATPSCharacterBase* Source = Rig.SpawnPlayer(FVector(0, 0, 100));
    ATPSCharacterBase* Target = Rig.SpawnPlayer(FVector(150, 0, 100));
    SetDownedDuration(*Source->GetHealthComponent(), 30);
    SetDownedDuration(*Target->GetHealthComponent(), 30);
    ApplyDamage(*Source->GetAbilitySystemComponent(), *Target->GetAbilitySystemComponent(), 100);
    TestTrue(TEXT("소생을 시작한다."), Source->GetHealthComponent()->TryStartRevive(Target));
    ApplyDamage(*Target->GetAbilitySystemComponent(), *Source->GetAbilitySystemComponent(), 100);
    TestTrue(TEXT("소생자가 빈사가 된다."), Source->GetHealthComponent()->IsDowned());
    TestFalse(TEXT("소생자 빈사 시 중단한다."), Target->GetHealthComponent()->IsBeingRevived());
    Source->GetHealthComponent()->Revive();
    TestTrue(TEXT("소생자 회복 후 다시 시작한다."), Source->GetHealthComponent()->TryStartRevive(Target));
    Target->GetHealthComponent()->UninitializeFromAbilitySystem();
    TestFalse(TEXT("대상 ASC 연결 해제 시 소생자를 즉시 해제한다."), Source->GetHealthComponent()->IsReviving());
    Target->GetHealthComponent()->InitializeWithAbilitySystem(Target->GetAbilitySystemComponent());
    TestTrue(TEXT("대상 ASC 재연결 후 다시 소생한다."), Source->GetHealthComponent()->TryStartRevive(Target));
    PDCharacterTestUtils::ConfigureHolderSocket(Target);
    Target->DispatchBeginPlay();
    Target->Destroy();
    TestFalse(TEXT("대상 제거 시 소생 상태가 남지 않는다."), Source->GetHealthComponent()->IsReviving());
    TestFalse(TEXT("대상 제거 시 시간 행동도 남지 않는다."), Source->GetPDAbilitySystemComponent()->IsTimedActionActive());
    Rig.TearDown();
    return true;
}

#endif
