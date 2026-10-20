#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"

#include "GameFramework/PlayerController.h"
#include "GameplayTagsManager.h"
#include "PADO/AbilitySystem/Attribute/PDMovementAttributeSet.h"
#include "PADO/AbilitySystem/Component/PDAbilitySourceComponent.h"
#include "PADO/AbilitySystem/Component/PDAbilitySystemComponent.h"
#include "PADO/AbilitySystem/Definition/PDSingleActionDefinition.h"
#include "PADO/AbilitySystem/Effect/PDGE_UnaimedMoveSpeedMultiplier.h"
#include "PADO/AbilitySystem/Fragment/PDApplyGameplayEffectFragment.h"
#include "PADO/AbilitySystem/Tag/PDAbilityGameplayTags.h"
#include "PADO/AbilitySystem/Targeting/PDSelfTargeting.h"
#include "PADO/Character/PDCharacterAbilityData.h"
#include "PADO/Character/PDPlayerState.h"
#include "PADO/Tests/PDCharacterTestUtils.h"
#include "PADO/Tests/PDTestWorldUtils.h"
#include "TPSCharacterBase.h"
#include "TPSCharacterMovementComponent.h"

namespace PDCharacterAbilityTests
{
	constexpr float BoostMultiplier = 1.2f;
	constexpr float BoostDuration = 5.0f;
	constexpr float BoostCooldown = 24.0f;

	struct FWorldScope
	{
		FWorldContext* Context = nullptr;
		UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(Context);
		~FWorldScope() { PDTestWorldUtils::DestroyTestWorld(World); }
	};

	FGameplayTag CooldownTag()
	{
		return UGameplayTagsManager::Get().RequestGameplayTag(
			TEXT("Cooldown.CharacterAbility"),
			false);
	}

	/** 긴급 가속과 같은 구성의 능력 DA다. */
	UPDCharacterAbilityData* MakeBoostAbility()
	{
		UPDCharacterAbilityData* Data = NewObject<UPDCharacterAbilityData>();
		UPDSingleActionDefinition* Definition = NewObject<UPDSingleActionDefinition>(Data);
		Definition->ActionTargeting = NewObject<UPDSelfTargeting>(Definition);
		Definition->ActionCooldown.CooldownTag = CooldownTag();
		Definition->ActionCooldown.Duration = BoostCooldown;
		Definition->ActionCooldown.bEnforceOnServer = true;

		UPDApplyGameplayEffectFragment* Fragment =
			NewObject<UPDApplyGameplayEffectFragment>(Definition);
		Fragment->EffectRecipe.EffectClass = UPDGE_UnaimedMoveSpeedMultiplier::StaticClass();
		FPDSetByCallerValueStruct Multiplier;
		Multiplier.DataTag = TAG_PD_Data_MoveSpeed_UnaimedMultiplier;
		Multiplier.Magnitude = BoostMultiplier;
		Fragment->EffectRecipe.SetByCallers.Add(Multiplier);
		FPDSetByCallerValueStruct Duration;
		Duration.DataTag = TAG_PD_Data_Effect_Duration;
		Duration.Magnitude = BoostDuration;
		Fragment->EffectRecipe.SetByCallers.Add(Duration);

		FPDActionHookStruct Hook;
		Hook.HookTag = TAG_PD_ActionHook_OnExecute;
		Hook.Fragments.Add(Fragment);
		Definition->ActionHooks.Add(MoveTemp(Hook));
		Data->Ability = Definition;
		return Data;
	}

	float UnaimedScale(const UAbilitySystemComponent& AbilitySystem)
	{
		return AbilitySystem.GetNumericAttribute(
			UPDMovementAttributeSet::GetUnaimedMoveSpeedScaleAttribute());
	}

	FActiveGameplayEffectHandle ApplyBoost(UAbilitySystemComponent& AbilitySystem)
	{
		const FGameplayEffectSpecHandle Spec = AbilitySystem.MakeOutgoingSpec(
			UPDGE_UnaimedMoveSpeedMultiplier::StaticClass(),
			1.0f,
			AbilitySystem.MakeEffectContext());
		Spec.Data->SetSetByCallerMagnitude(TAG_PD_Data_MoveSpeed_UnaimedMultiplier, BoostMultiplier);
		Spec.Data->SetSetByCallerMagnitude(TAG_PD_Data_Effect_Duration, BoostDuration);
		return AbilitySystem.ApplyGameplayEffectSpecToSelf(*Spec.Data.Get());
	}

	/** 실제 게임처럼 컨트롤러의 PlayerState로 빙의시킨 캐릭터다. 능력 DA는 스폰 전에 넣는다. */
	ATPSCharacterBase* SpawnPossessedCharacter(UWorld* World, UPDCharacterAbilityData* Ability)
	{
		ATPSCharacterBase* Character = World->SpawnActorDeferred<ATPSCharacterBase>(
			ATPSCharacterBase::StaticClass(),
			FTransform::Identity);
		APDPlayerState* PlayerState = PDCharacterTestUtils::SpawnPlayerState(World);
		APlayerController* Controller = World->SpawnActor<APlayerController>();
		if (!Character || !PlayerState || !Controller)
		{
			return nullptr;
		}

		FindFProperty<FObjectProperty>(ATPSCharacterBase::StaticClass(), TEXT("CharacterAbility"))
			->SetObjectPropertyValue_InContainer(Character, Ability);
		Character->FinishSpawning(FTransform::Identity);
		Controller->PlayerState = PlayerState;
		PlayerState->SetOwner(Controller);
		Controller->Possess(Character);
		return Character;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDCharacterAbilityDataValidationTest,
	"PADO.Character.Ability.DataValidation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDCharacterAbilityDataValidationTest::RunTest(const FString& Parameters)
{
	using namespace PDCharacterAbilityTests;
	if (!TestTrue(TEXT("The cooldown tag is registered in DefaultGameplayTags.ini"), CooldownTag().IsValid()))
	{
		return false;
	}

	FString Error;
	UPDCharacterAbilityData* Data = MakeBoostAbility();
	TestTrue(TEXT("The emergency boost layout is valid"), Data->Validate(Error));

	Data->Ability->ActionCooldown.bEnforceOnServer = false;
	TestFalse(TEXT("A character ability cooldown must be checked on the server"), Data->Validate(Error));

	Data->Ability = nullptr;
	TestFalse(TEXT("A character ability data asset needs an ability"), Data->Validate(Error));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDCharacterAbilityUnaimedSpeedTest,
	"PADO.Character.Ability.UnaimedSpeed",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDCharacterAbilityUnaimedSpeedTest::RunTest(const FString& Parameters)
{
	using namespace PDCharacterAbilityTests;
	FWorldScope Scope;
	ATPSCharacterBase* Body = PDCharacterTestUtils::SpawnPlayerCharacter(Scope.World);
	if (!TestNotNull(TEXT("Player character"), Body)) return false;
	UPDAbilitySystemComponent* AbilitySystem = Body->GetPDAbilitySystemComponent();
	UTPSCharacterMovementComponent* Movement = Body->GetTPSMovement();
	Movement->SetMovementMode(MOVE_Walking);

	TestEqual(TEXT("No effect leaves the scale at 1"), UnaimedScale(*AbilitySystem), 1.0f);
	TestEqual(TEXT("No effect leaves running speed unchanged"), Movement->GetMaxSpeed(), Movement->RunningSpeed);

	const FActiveGameplayEffectHandle Handle = ApplyBoost(*AbilitySystem);
	ApplyBoost(*AbilitySystem);
	TestEqual(TEXT("A second application does not multiply the scale again"),
		UnaimedScale(*AbilitySystem), BoostMultiplier);
	TestEqual(TEXT("Only one stack is active"),
		AbilitySystem->GetCurrentStackCount(Handle), 1);
	TestEqual(TEXT("Unaimed running is faster"),
		Movement->GetMaxSpeed(), Movement->RunningSpeed * BoostMultiplier, 0.01f);

	Movement->SetWantsToAim(true);
	TestEqual(TEXT("Aimed movement keeps its speed"), Movement->GetMaxSpeed(), Movement->AimingSpeed, 0.01f);
	Movement->SetWantsToAim(false);

	AbilitySystem->RemoveActiveGameplayEffect(Handle);
	TestEqual(TEXT("Removing the effect restores the scale"), UnaimedScale(*AbilitySystem), 1.0f);
	TestEqual(TEXT("Removing the effect restores running speed"),
		Movement->GetMaxSpeed(), Movement->RunningSpeed, 0.01f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDCharacterAbilityGrantAndUseTest,
	"PADO.Character.Ability.GrantAndUse",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDCharacterAbilityGrantAndUseTest::RunTest(const FString& Parameters)
{
	using namespace PDCharacterAbilityTests;
	FWorldScope Scope;
	ATPSCharacterBase* Body = SpawnPossessedCharacter(Scope.World, MakeBoostAbility());
	if (!TestNotNull(TEXT("Possessed character"), Body)) return false;
	APDPlayerState* PlayerState = Body->GetPlayerState<APDPlayerState>();
	UPDAbilitySystemComponent* AbilitySystem = PlayerState->GetPDAbilitySystemComponent();
	UPDAbilitySourceComponent* Source = Body->GetCharacterAbilitySource();

	const FGameplayAbilitySpec* Spec =
		AbilitySystem->FindAbilitySpecFromHandle(Source->GetGrantedAbilityHandle());
	if (!TestNotNull(TEXT("Possession grants the ability to the PlayerState's ASC"), Spec)) return false;
	TestTrue(TEXT("The body's source component owns the grant"), Spec->SourceObject.Get() == Source);

	// 테스트 World에는 NetDriver와 LocalPlayer가 없어 엔진(5.8)이 이 컨트롤러를 로컬로 보지 않는다.
	// 그러면 LocalPredicted 능력이 실행되지 않으므로, 컨트롤러 없이 권한으로 로컬 판정되게 한다.
	// InitAbilityActorInfo는 찾지 못한 컨트롤러를 비우지 않으므로 직접 비운다.
	AbilitySystem->AbilityActorInfo->PlayerController = nullptr;

	TestTrue(TEXT("Pressing the ability activates it"), Body->PressCharacterAbility());
	Body->ReleaseCharacterAbility();
	TestEqual(TEXT("The ability applies the unaimed speed boost"), UnaimedScale(*AbilitySystem), BoostMultiplier);
	TestTrue(TEXT("The cooldown starts from the activation"),
		AbilitySystem->GetActionCooldownRemaining(CooldownTag()) > BoostCooldown - 1.0f);

	AbilitySystem->RemoveActiveGameplayEffectBySourceEffect(
		UPDGE_UnaimedMoveSpeedMultiplier::StaticClass(),
		nullptr);
	TestFalse(TEXT("A press during the cooldown is refused"), Body->PressCharacterAbility());
	Body->ReleaseCharacterAbility();
	TestEqual(TEXT("A press during the cooldown does nothing"), UnaimedScale(*AbilitySystem), 1.0f);

	// 쿨다운을 비운 뒤에도 손을 쓸 수 없는 상태(다운·사망)면 쓰지 못한다.
	AbilitySystem->ClearLocalActionCooldown(CooldownTag());
	AbilitySystem->RemoveActiveEffectsWithGrantedTags(FGameplayTagContainer(CooldownTag()));
	AbilitySystem->AddLooseGameplayTag(TAG_PD_State_HandsBlocked);
	Body->PressCharacterAbility();
	Body->ReleaseCharacterAbility();
	TestEqual(TEXT("A blocked body cannot use the ability"), UnaimedScale(*AbilitySystem), 1.0f);
	AbilitySystem->RemoveLooseGameplayTag(TAG_PD_State_HandsBlocked);
	TestTrue(TEXT("Once unblocked and off cooldown it works again"), Body->PressCharacterAbility());
	Body->ReleaseCharacterAbility();
	TestEqual(TEXT("The second use applies the boost"), UnaimedScale(*AbilitySystem), BoostMultiplier);

	// 몸이 사라지면 그 몸이 부여한 능력도 회수한다. 쿨다운은 PlayerState의 ASC에 남는다.
	// 몸의 EndPlay는 BeginPlay를 거친 액터에서만 돈다.
	const FGameplayAbilitySpecHandle GrantedHandle = Source->GetGrantedAbilityHandle();
	Body->DispatchBeginPlay();
	Body->Destroy();
	TestNull(TEXT("Destroying the body revokes its ability"),
		AbilitySystem->FindAbilitySpecFromHandle(GrantedHandle));
	TestTrue(TEXT("The cooldown stays on the PlayerState's ASC"),
		AbilitySystem->HasMatchingGameplayTag(CooldownTag()));
	return true;
}

#endif
