#if WITH_DEV_AUTOMATION_TESTS

#include "TPSAnimInstance.h"
#include "TPSCharacterMovementComponent.h"
#include "Animation/AnimClassInterface.h"
#include "Animation/BlendProfile.h"
#include "PoseSearch/AnimNode_MotionMatching.h"
#include "PoseSearch/MotionMatchingAnimNodeLibrary.h"
#include "PoseSearch/PoseSearchDatabase.h"
#include "UObject/StructOnScope.h"

#include "Components/SkeletalMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Item/Component/PDHeldItemComponent.h"
#include "Item/Definition/PDItemDefinition.h"
#include "Item/PDWorldItemActor.h"
#include "Item/Tag/PDItemGameplayTags.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "Tests/PDCharacterTestUtils.h"
#include "Tests/PDTestWorldUtils.h"
#include "UObject/UnrealType.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTPSRemoteAimStateTest,
    "PADO.TPS.Animation.RemoteAimState",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTPSRemoteAimStateTest::RunTest(const FString&)
{
    FWorldContext* Context = nullptr;
    UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(Context);
    if (!TestNotNull(TEXT("Create world"), World)) return false;
    ON_SCOPE_EXIT { PDTestWorldUtils::DestroyTestWorld(World); };
    ATPSCharacterBase* Body = PDCharacterTestUtils::SpawnPlayerCharacter(World);
    if (!TestNotNull(TEXT("Spawn body"), Body)) return false;
    FBoolProperty* RequireItem = FindFProperty<FBoolProperty>(Body->GetClass(), TEXT("bRequireHeldItemToAim"));
    UFunction* Receive = Body->FindFunction(TEXT("ServerSetAimState"));
    if (!TestNotNull(TEXT("Aim policy"), RequireItem) || !TestNotNull(TEXT("Aim RPC"), Receive)) return false;
    RequireItem->SetPropertyValue_InContainer(Body, false);
    auto Send = [&](EPDAimState State)
    {
        struct { EPDAimState NewAimState; } Args{State};
        Body->ProcessEvent(Receive, &Args);
    };
    Send(EPDAimState::Shouldered);
    TestTrue(TEXT("Remote shouldered is not collapsed into aiming"), Body->GetAimState() == EPDAimState::Shouldered);
    Send(EPDAimState::Aiming);
    TestTrue(TEXT("Remote toggle aiming remains distinct"), Body->GetAimState() == EPDAimState::Aiming);
    Send(static_cast<EPDAimState>(255));
    TestTrue(TEXT("Invalid network enum does not replace state"), Body->GetAimState() == EPDAimState::Aiming);
    Send(EPDAimState::Idle);
    TestTrue(TEXT("Release clears remote state"), Body->GetAimState() == EPDAimState::Idle);
    TestFalse(TEXT("Presentation RPC does not change movement intent"), Body->GetTPSMovement()->IsAiming());
    RequireItem->SetPropertyValue_InContainer(Body, true);
    Send(EPDAimState::Shouldered);
    TestTrue(TEXT("Server refuses aim without required held item"), Body->GetAimState() == EPDAimState::Idle);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTPSAnimInstanceHeldPoseTest,
	"PADO.TPS.Animation.HeldPose",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTPSAnimInstanceHeldPoseTest::RunTest(const FString& Parameters)
{
	const FEnumProperty* Property = FindFProperty<FEnumProperty>(UTPSAnimInstance::StaticClass(), TEXT("HeldPose"));
	if (!TestNotNull(TEXT("AnimBP inherits HeldPose"), Property)) return false;
	TestTrue(TEXT("AnimBP can read HeldPose"), Property->HasAllPropertyFlags(CPF_BlueprintVisible | CPF_BlueprintReadOnly));
	TestEqual(TEXT("HeldPose uses the item presentation enum"), Property->GetEnum(), StaticEnum<EPDHeldPose>());

	FWorldContext* Context = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(Context);
	if (!TestNotNull(TEXT("Create test world"), World)) return false;
	ON_SCOPE_EXIT { PDTestWorldUtils::DestroyTestWorld(World); };
	ATPSCharacterBase* Character = PDCharacterTestUtils::SpawnPlayerCharacter(World);
	if (!TestNotNull(TEXT("Spawn character"), Character)
		|| !TestTrue(TEXT("Configure hand attachment"), PDCharacterTestUtils::ConfigureHolderSocket(Character))) return false;

	UTPSAnimInstance* Anim = NewObject<UTPSAnimInstance>(Character->GetMesh());
	Anim->NativeInitializeAnimation();
	Anim->NativeUpdateAnimation(1.f / 60.f);
	TestEqual(TEXT("Empty hands use Default"), Anim->HeldPose, EPDHeldPose::Default);

	UPDHeldItemComponent* Hand = Character->GetHeldItemComponent();
	auto PickUp = [&](EPDHeldPose Pose)
	{
		APDWorldItemActor* Item = World->SpawnActor<APDWorldItemActor>();
		if (!TestNotNull(TEXT("Spawn held item"), Item)) return static_cast<APDWorldItemActor*>(nullptr);
		UPDItemDefinition* Definition = NewObject<UPDItemDefinition>(Item);
		Definition->ItemId = TAG_PD_Item_Id_Weapon_AssaultRifle;
		Definition->Presentation.StaticMesh = NewObject<UStaticMesh>(Definition);
		Definition->Presentation.bSimulatePhysicsInWorld = false;
		Definition->Presentation.HeldPose = Pose;
		if (!TestTrue(TEXT("Initialize item"), Item->InitializeItem(Definition))
			|| !TestTrue(TEXT("Pick up item"), Hand->TryPickUp(Item))) return static_cast<APDWorldItemActor*>(nullptr);
		Anim->NativeUpdateAnimation(1.f / 60.f);
		return Item;
	};

	APDWorldItemActor* First = PickUp(EPDHeldPose::AssaultRifle);
	if (!First) return false;
	TestEqual(TEXT("Pickup supplies the item's pose"), Anim->HeldPose, EPDHeldPose::AssaultRifle);
	Character->StartShouldering();
	Anim->NativeUpdateAnimation(1.f / 60.f);
	TestTrue(TEXT("Shouldering releases the root rotation offset"), Anim->TPSGetOffsetRootRotationMode() == EOffsetRootBoneMode::Release);
	TestEqual(TEXT("Shouldering blends out root rotation in 0.05 seconds"), Anim->TPSGetOffsetRootRotationHalfLife(), 0.05);
	TestEqual(TEXT("Shouldering uses the raised-weapon turn rate"), Character->GetTPSMovement()->RotationRate.Yaw, 1440.0);
	Character->ToggleAiming();
	Anim->NativeUpdateAnimation(1.f / 60.f);
	TestTrue(TEXT("Switching from shouldered to aiming keeps root rotation released"), Anim->TPSGetOffsetRootRotationMode() == EOffsetRootBoneMode::Release);
	Character->ToggleAiming();
	Anim->NativeUpdateAnimation(1.f / 60.f);
	TestTrue(TEXT("Releasing aim restores accumulated root rotation"), Anim->TPSGetOffsetRootRotationMode() == EOffsetRootBoneMode::Accumulate);
	TestEqual(TEXT("Releasing aim restores the original root rotation half-life"), Anim->TPSGetOffsetRootRotationHalfLife(), 0.1);
	TestEqual(TEXT("Releasing aim restores the original body turn rate"), Character->GetTPSMovement()->RotationRate.Yaw, 540.0);
	if (!TestTrue(TEXT("Drop first item"), Hand->DropHeldItem(First->GetActorTransform(), FVector::ZeroVector))) return false;
	Anim->NativeUpdateAnimation(1.f / 60.f);
	TestEqual(TEXT("Drop clears the previous pose"), Anim->HeldPose, EPDHeldPose::Default);

	APDWorldItemActor* Second = PickUp(EPDHeldPose::SniperRifle);
	if (!Second) return false;
	TestEqual(TEXT("A different item replaces the previous pose"), Anim->HeldPose, EPDHeldPose::SniperRifle);
	Anim->NativeInitializeAnimation();
	TestEqual(TEXT("Reinitialization clears cached pose"), Anim->HeldPose, EPDHeldPose::Default);
	Anim->NativeUpdateAnimation(1.f / 60.f);
	TestEqual(TEXT("Update restores the current item's pose"), Anim->HeldPose, EPDHeldPose::SniperRifle);
	Second->Destroy();
	Anim->NativeUpdateAnimation(1.f / 60.f);
	TestEqual(TEXT("Item destruction clears the pose"), Anim->HeldPose, EPDHeldPose::Default);

	UTPSAnimInstance* Preview = NewObject<UTPSAnimInstance>(NewObject<USkeletalMeshComponent>());
	Preview->HeldPose = EPDHeldPose::SniperRifle;
	Preview->NativeUpdateAnimation(1.f / 60.f);
	TestEqual(TEXT("An ownerless preview clears cached pose"), Preview->HeldPose, EPDHeldPose::Default);
	for (const EPDHeldPose Pose : {EPDHeldPose::Pistol, EPDHeldPose::AssaultRifle,
		EPDHeldPose::Shotgun, EPDHeldPose::SniperRifle})
	{
		APDWorldItemActor* Item = PickUp(Pose);
		if (!Item) return false;
		TestEqual(TEXT("Equipping preserves each weapon's distinct pose"), Anim->HeldPose, Pose);
		if (!Hand->DropHeldItem(Item->GetActorTransform(), FVector::ZeroVector)) return false;
		Anim->NativeUpdateAnimation(1.f / 60.f);
		TestEqual(TEXT("Dropping each weapon restores the unarmed pose"), Anim->HeldPose, EPDHeldPose::Default);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTPSHoldArmsWeightTest,
	"PADO.TPS.Animation.WeaponBodySkipsHoldOverlay",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTPSHoldArmsWeightTest::RunTest(const FString& Parameters)
{
	FWorldContext* Context = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(Context);
	if (!TestNotNull(TEXT("Create test world"), World)) return false;
	ON_SCOPE_EXIT { PDTestWorldUtils::DestroyTestWorld(World); };
	ATPSCharacterBase* Character = PDCharacterTestUtils::SpawnPlayerCharacter(World);
	if (!TestNotNull(TEXT("Spawn character"), Character)) return false;

	UTPSAnimInstance* Anim = NewObject<UTPSAnimInstance>(Character->GetMesh());
	Anim->NativeInitializeAnimation();
	Anim->NativeUpdateAnimation(1.f / 60.f);
	TestEqual(TEXT("Clips without weapon arms receive the Hold layer"), Anim->TPSHoldArmsWeight, 1.0f);
	Anim->CurrentDatabaseTags = { TEXT("Lands"), UTPSAnimInstance::GetWeaponBodyDatabaseTag() };
	Anim->NativeUpdateAnimation(1.f / 60.f);
	TestEqual(TEXT("Clips holding the weapon keep their own arms"), Anim->TPSHoldArmsWeight, 0.0f);
	Anim->CurrentDatabaseTags = { TEXT("Lands") };
	Anim->NativeUpdateAnimation(1.f / 60.f);
	TestEqual(TEXT("Clips without weapon arms restore the Hold layer"), Anim->TPSHoldArmsWeight, 1.0f);
	Anim->CurrentDatabaseTags = { UTPSAnimInstance::GetWeaponBodyDatabaseTag() };
	Anim->NativeUpdateAnimation(1.f / 60.f);
	Anim->NativeInitializeAnimation();
	TestEqual(TEXT("Reinitialization restores the Hold layer"), Anim->TPSHoldArmsWeight, 1.0f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTPSMotionMatchingBlendPreservationTest,
    "PADO.TPS.Animation.MotionMatchingPreservesBlendSettings",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTPSMotionMatchingBlendPreservationTest::RunTest(const FString& Parameters)
{
    UClass* Class = LoadClass<UTPSAnimInstance>(nullptr,
        TEXT("/Game/PADO/Player/ABP_PADOPlayer.ABP_PADOPlayer_C"));
    if (!TestNotNull(TEXT("Player animation class"), Class)) return false;
    auto* Anim = NewObject<UTPSAnimInstance>(NewObject<USkeletalMeshComponent>(), Class);
    const auto* Interface = IAnimClassInterface::GetFromClass(Class);
    if (!TestNotNull(TEXT("Animation class interface"), Interface)) return false;
    const auto& Properties = Interface->GetAnimNodeProperties();
    int32 Index = INDEX_NONE;
    for (int32 I = 0; I < Properties.Num(); ++I)
        if (Properties[I]->Struct == FAnimNode_MotionMatching::StaticStruct()) { Index = I; break; }
    if (!TestTrue(TEXT("Motion Matching node exists"), Index != INDEX_NONE)) return false;
    const FAnimNodeReference Node(Anim, Index);
    EAnimNodeReferenceConversionResult Conversion;
    const auto Reference = UMotionMatchingAnimNodeLibrary::ConvertToMotionMatchingNode(Node, Conversion);
    FStructOnScope SettingsStorage(StaticStruct<FMotionMatchingBlueprintBlendSettings>());
    auto& Settings = *reinterpret_cast<FMotionMatchingBlueprintBlendSettings*>(SettingsStorage.GetStructMemory());
    bool bValid = false;
    UMotionMatchingAnimNodeLibrary::GetMotionMatchingBlendSettings(Reference, Settings, bValid);
    if (!TestTrue(TEXT("Readable Motion Matching settings"), bValid)) return false;
    UBlendProfile* Profile = Settings.BlendProfile;
    if (!TestNotNull(TEXT("Authored per-bone blend profile"), Profile)) return false;
    const auto Option = Settings.BlendOption;
    const bool bInertialBlend = Settings.bUseInertialBlend;
    // Ground movement, rising, and landing each supply their own dynamic time.
    for (float BlendTime : {0.5f, 0.15f, 0.2f})
    {
        Settings.BlendTime = BlendTime;
        UMotionMatchingAnimNodeLibrary::OverrideMotionMatchingBlendSettings(Reference, Settings);
        Anim->TPSUpdateMotionMatchingPostSelection(Node);
        UMotionMatchingAnimNodeLibrary::GetMotionMatchingBlendSettings(Reference, Settings, bValid);
        TestTrue(TEXT("Settings remain readable"), bValid);
        TestEqual(TEXT("Selection preserves dynamic blend time"), Settings.BlendTime, BlendTime);
        TestTrue(TEXT("Selection preserves per-bone profile"), Settings.BlendProfile == Profile);
        TestTrue(TEXT("Selection preserves blend option"), Settings.BlendOption == Option);
        TestEqual(TEXT("Selection preserves inertial setting"), Settings.bUseInertialBlend, bInertialBlend);
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTPSRifleLocomotionRoutingTest,
    "PADO.TPS.Animation.RifleLocomotionRouting",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTPSRifleLocomotionRoutingTest::RunTest(const FString& Parameters)
{
    UClass* Class = LoadClass<UTPSAnimInstance>(nullptr,
        TEXT("/Game/PADO/Player/ABP_PADOPlayer.ABP_PADOPlayer_C"));
    if (!TestNotNull(TEXT("Player animation class"), Class)) return false;
    auto* Anim = NewObject<UTPSAnimInstance>(NewObject<USkeletalMeshComponent>(), Class);
    Anim->NativeInitializeAnimation();
    // The sample BP's preview CharacterProperties has JustLanded enabled. A real
    // character publishes fresh properties before searching; this fixture must do so too.
    auto* CharacterProperties = FindFProperty<FStructProperty>(Class, TEXT("CharacterProperties"));
    if (!TestNotNull(TEXT("Character snapshot"), CharacterProperties)) return false;
    FBoolProperty* JustLanded = nullptr;
    for (TFieldIterator<FBoolProperty> It(CharacterProperties->Struct); It; ++It)
        if (It->GetName() == TEXT("JustLanded") || It->GetName().StartsWith(TEXT("JustLanded_")))
            JustLanded = *It;
    if (!TestNotNull(TEXT("Landing flag in character snapshot"), JustLanded)) return false;
    JustLanded->SetPropertyValue_InContainer(CharacterProperties->ContainerPtrToValuePtr<void>(Anim), false);
    TestFalse(TEXT("Ground fixture is not a landing"), Anim->TPSJustLandedLight() || Anim->TPSJustLandedHeavy());
    auto SetEnum = [this, Anim, Class](const TCHAR* Name, const TCHAR* Label)
    {
        FProperty* Property = Class->FindPropertyByName(Name);
        auto* Byte = CastField<FByteProperty>(Property);
        auto* Enum = CastField<FEnumProperty>(Property);
        UEnum* Type = Byte ? Byte->Enum.Get() : Enum ? Enum->GetEnum() : nullptr;
        if (!TestNotNull(Name, Type)) return false;
        int64 Value = Type->GetValueByNameString(Label);
        // GASP user-defined enums serialize NewEnumeratorN, while their labels are OnGround/Run/etc.
        for (int32 I = 0; Value == INDEX_NONE && I < Type->NumEnums(); ++I)
        {
            FString Display = Type->GetDisplayNameTextByIndex(I).ToString();
            Display.ReplaceInline(TEXT(" "), TEXT(""));
            Display.ReplaceInline(TEXT("_"), TEXT(""));
            if (Display.Equals(Label, ESearchCase::IgnoreCase)) Value = Type->GetValueByIndex(I);
        }
        if (!TestTrue(Name, Value != INDEX_NONE)) return false;
        if (Byte) Byte->SetPropertyValue_InContainer(Anim, uint8(Value));
        else Enum->GetUnderlyingProperty()->SetIntPropertyValue(Enum->ContainerPtrToValuePtr<void>(Anim), Value);
        return true;
    };
    for (const auto& State : {TPair<const TCHAR*, const TCHAR*>(TEXT("MovementMode"), TEXT("OnGround")),
        {TEXT("MovementMode_LastFrame"), TEXT("OnGround")}, {TEXT("MovementState"), TEXT("Moving")},
        {TEXT("MovementState_LastFrame"), TEXT("Moving")}, {TEXT("Stance"), TEXT("Stand")},
        {TEXT("Stance_LastFrame"), TEXT("Stand")}, {TEXT("Gait"), TEXT("Run")}, {TEXT("Gait_LastFrame"), TEXT("Run")}})
    {
        if (!SetEnum(State.Key, State.Value)) return false;
    }
    const auto* Interface = IAnimClassInterface::GetFromClass(Class);
    if (!TestNotNull(TEXT("Animation class interface"), Interface)) return false;
    int32 Index = INDEX_NONE;
    const auto& Properties = Interface->GetAnimNodeProperties();
    for (int32 I = 0; I < Properties.Num(); ++I)
        if (Properties[I]->Struct == FAnimNode_MotionMatching::StaticStruct()) { Index = I; break; }
    if (!TestTrue(TEXT("Motion Matching node"), Index != INDEX_NONE)) return false;
    const FAnimNodeReference Node(Anim, Index);
    const FString RifleRoot(TEXT("/Game/PADO/Player/Anims/MHC/RifleLocomotion/"));
    // The long guns share the rifle set's non-aim motion; their aim poses stay per weapon.
    const TArray<EPDHeldPose> RifleSet{EPDHeldPose::AssaultRifle, EPDHeldPose::Shotgun, EPDHeldPose::SniperRifle};
    for (const EPDHeldPose Pose : {EPDHeldPose::Default, EPDHeldPose::AssaultRifle, EPDHeldPose::Pistol,
        EPDHeldPose::Shotgun, EPDHeldPose::SniperRifle, EPDHeldPose::Default})
    {
        const bool bChanged = Anim->HeldPose != Pose;
        Anim->HeldPose = Pose;
        if (bChanged)
            TestTrue(TEXT("Item change interrupts the previous database"), Anim->TPSGetMMInterruptMode() == EPoseSearchInterruptMode::InterruptOnDatabaseChange);
        Anim->TPSUpdateMotionMatching(Node);
        TestFalse(TEXT("Chooser returns databases"), Anim->ValidDatabases.IsEmpty());
        for (const UPoseSearchDatabase* Database : Anim->ValidDatabases)
        {
            TestNotNull(TEXT("Selected database"), Database);
            if (!Database) continue;
            const bool bRifle = Database->GetPathName().StartsWith(RifleRoot);
            TestEqual(FString::Printf(TEXT("Pose %d routes %s"), int32(Pose), *Database->GetPathName()), bRifle, RifleSet.Contains(Pose));
            if (bRifle)
                TestTrue(TEXT("Rifle database declares its own arms"), Database->Tags.Contains(UTPSAnimInstance::GetWeaponBodyDatabaseTag()));
        }
        TestTrue(TEXT("The next unchanged search resumes ordinary continuation"), Anim->TPSGetMMInterruptMode() == EPoseSearchInterruptMode::DoNotInterrupt);
    }
    // Jumps and landings belong to the rifle set too, so the Hold layer never switches inside it.
    for (const EPDHeldPose Pose : RifleSet)
    {
        Anim->HeldPose = Pose;
        for (const bool bLanding : {false, true})
        {
            JustLanded->SetPropertyValue_InContainer(CharacterProperties->ContainerPtrToValuePtr<void>(Anim), bLanding);
            const TCHAR* Mode = bLanding ? TEXT("OnGround") : TEXT("InAir");
            if (!SetEnum(TEXT("MovementMode"), Mode) || !SetEnum(TEXT("MovementMode_LastFrame"), Mode)) return false;
            Anim->TPSUpdateMotionMatching(Node);
            const TCHAR* Kind = bLanding ? TEXT("Lands") : TEXT("Jumps");
            TestTrue(FString::Printf(TEXT("Pose %d %s state searches %s"), int32(Pose), Mode, Kind), Anim->ValidDatabases.ContainsByPredicate(
                [Kind](const UPoseSearchDatabase* Database) { return Database && Database->GetName().Contains(Kind); }));
            for (const UPoseSearchDatabase* Database : Anim->ValidDatabases)
                TestTrue(FString::Printf(TEXT("Pose %d %s database holds the weapon: %s"), int32(Pose), Mode, *GetPathNameSafe(Database)),
                    Database && Database->GetPathName().StartsWith(RifleRoot) && Database->Tags.Contains(UTPSAnimInstance::GetWeaponBodyDatabaseTag()));
        }
    }
    return true;
}

#endif
