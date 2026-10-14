#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "Camera/CameraComponent.h"
#include "EnhancedPlayerInput.h"
#include "InputAction.h"
#include "InputMappingContext.h"
#include "UserSettings/EnhancedInputUserSettings.h"
#include "Character/PDPlayerController.h"
#include "Character/PDPlayerState.h"
#include "Character/PDRecoilComponent.h"
#include "Item/Component/PDHeldItemComponent.h"
#include "Item/Definition/PDItemDefinition.h"
#include "Item/PDWorldItemActor.h"
#include "Item/Tag/PDItemGameplayTags.h"
#include "Item/Trait/PDItemRecoilTrait.h"
#include "Settings/PDGameUserSettings.h"
#include "Tests/PDCharacterTestUtils.h"
#include "Tests/PDTestWorldUtils.h"
#include "TPSCharacterBase.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDPlayerLookCameraOptionsTest, "PADO.Player.Options.LookCamera",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDPlayerLookCameraOptionsTest::RunTest(const FString&)
{
    UPDGameUserSettings* Settings = UPDGameUserSettings::Get();
    if (!TestNotNull(TEXT("Active player settings exist"), Settings)) return false;
    const float OldMouse = Settings->GetMouseSensitivity();
    const float OldAim = Settings->GetAimSensitivity();
    const float OldFOV = Settings->GetFieldOfView();
    const bool OldInvert = Settings->IsMouseYInverted();
    FWorldContext* Context = nullptr;
    UWorld* World = PDTestWorldUtils::CreateTestWorld(Context);
    ON_SCOPE_EXIT
    {
        Settings->SetMouseSensitivity(OldMouse);
        Settings->SetAimSensitivity(OldAim);
        Settings->SetFieldOfView(OldFOV);
        Settings->SetMouseYInverted(OldInvert);
        PDTestWorldUtils::DestroyTestWorld(World);
    };
    UClass* ControllerClass = LoadClass<APDPlayerController>(nullptr,
        TEXT("/Game/PADO/Player/BP_PADOPlayerController.BP_PADOPlayerController_C"));
    UInputAction* Look = LoadObject<UInputAction>(nullptr, TEXT("/Game/PADO/GASP/Input/IA_Look.IA_Look"));
    if (!TestNotNull(TEXT("Controller asset exists"), ControllerClass) || !TestNotNull(TEXT("Look action exists"), Look)
        || !TestNotNull(TEXT("Test world exists"), World)) return false;
    APDPlayerController* Controller = World->SpawnActor<APDPlayerController>(ControllerClass);
    ATPSCharacterBase* Body = PDCharacterTestUtils::SpawnPlayerCharacter(World);
    if (!TestNotNull(TEXT("Player controller exists"), Controller) || !TestNotNull(TEXT("Player body exists"), Body)) return false;
    Controller->PlayerState = Body->GetPlayerState();
    Controller->SetAsLocalPlayerController();
    Controller->Possess(Body);
    Controller->InitInputSystem();
    UEnhancedPlayerInput* Input = Cast<UEnhancedPlayerInput>(Controller->PlayerInput);
    if (!TestNotNull(TEXT("Real Enhanced Input is used"), Input) || !TestNotNull(TEXT("Input bindings exist"), Controller->InputComponent.Get())) return false;
    const TArray<UInputComponent*> Stack = {Controller->InputComponent.Get()};
    const auto InjectLook = [Controller, Input, Look, &Stack](FVector2D Value)
    {
        Controller->RotationInput = FRotator::ZeroRotator;
        Input->InjectInputForAction(Look, FInputActionValue(Value));
        Controller->PlayerInput->ProcessInputStack(Stack, 1.f / 60.f, false);
        return Controller->RotationInput;
    };

    UPDItemDefinition* Definition = NewObject<UPDItemDefinition>(GetTransientPackage());
    Definition->ItemId = TAG_PD_Item_Id_Weapon_AssaultRifle;
    Definition->Presentation.bSimulatePhysicsInWorld = false;
    UPDItemRecoilTrait* Trait = NewObject<UPDItemRecoilTrait>(Definition);
    Trait->PitchPerShot = 1.f;
    Trait->PitchVariance = 0.f;
    Trait->YawPerShotMin = Trait->YawPerShotMax = 0.f;
    Trait->RecoveryDelay = 1000.f;
    Definition->Traits.Add(Trait);
    APDWorldItemActor* Weapon = World->SpawnActor<APDWorldItemActor>();
    if (!TestNotNull(TEXT("Weapon exists"), Weapon)
        || !TestTrue(TEXT("Hand socket is configured"), PDCharacterTestUtils::ConfigureHolderSocket(Body))
        || !TestTrue(TEXT("Weapon is initialized"), Weapon->InitializeItem(Definition))
        || !TestTrue(TEXT("Player can hold the test weapon"), Body->GetHeldItemComponent()->TryPickUp(Weapon))) return false;

    Settings->SetMouseSensitivity(2.f);
    Settings->SetAimSensitivity(.5f);
    Settings->SetMouseYInverted(false);
    // The project enables legacy controller scales; compare against those without modifying them.
    PRAGMA_DISABLE_DEPRECATION_WARNINGS
    const double YawScale = Controller->GetDeprecatedInputYawScale();
    const double PitchScale = Controller->GetDeprecatedInputPitchScale();
    PRAGMA_ENABLE_DEPRECATION_WARNINGS
    Body->SetAimState(EPDAimState::Idle);
    FRotator Rotation = InjectLook(FVector2D(1.f, 2.f));
    TestEqual(TEXT("Idle look applies mouse sensitivity once"), Rotation.Yaw, 2.0 * YawScale, .001);
    TestEqual(TEXT("Idle pitch applies the same sensitivity"), Rotation.Pitch, 4.0 * PitchScale, .001);
    for (const EPDAimState State : {EPDAimState::Shouldered, EPDAimState::Aiming})
    {
        Body->SetAimState(State);
        Rotation = InjectLook(FVector2D(1.f, 2.f));
        TestEqual(TEXT("Raised weapon adds aim sensitivity"), Rotation.Yaw, YawScale, .001);
        TestEqual(TEXT("Raised pitch adds aim sensitivity"), Rotation.Pitch, 2.0 * PitchScale, .001);
    }
    Body->SetAimState(EPDAimState::Idle);
    Settings->SetMouseYInverted(true);
    Rotation = InjectLook(FVector2D(1.f, 2.f));
    TestEqual(TEXT("Inversion leaves horizontal look unchanged"), Rotation.Yaw, 2.0 * YawScale, .001);
    TestEqual(TEXT("Inversion flips final vertical look"), Rotation.Pitch, -4.0 * PitchScale, .001);

    // Actual shot notifications and input bindings must agree on the recoil compensation direction and amount.
    Body->DispatchBeginPlay();
    UPDRecoilComponent* Recoil = Body->GetRecoilComponent();
    const auto Shoot = [Body, Recoil, Weapon]
    {
        Body->GetHeldItemComponent()->OnLocalShotFired.Broadcast(Weapon);
        Recoil->TickComponent(.1f, LEVELTICK_All, nullptr);
    };
    Settings->SetMouseYInverted(false);
    Shoot();
    TestTrue(TEXT("Shot starts recoil recovery"), Recoil->HasActiveRecoil());
    InjectLook(FVector2D(0.f, -.5f));
    TestTrue(TEXT("Input in the shot direction does not erase recovery"), Recoil->HasActiveRecoil());
    InjectLook(FVector2D(0.f, .25f));
    TestTrue(TEXT("Half of the scaled counter-input leaves half the recovery"), Recoil->HasActiveRecoil());
    InjectLook(FVector2D(0.f, .25f));
    TestFalse(TEXT("Scaled counter-input fully compensates recovery"), Recoil->HasActiveRecoil());
    Settings->SetMouseYInverted(true);
    Shoot();
    InjectLook(FVector2D(0.f, -.5f));
    TestFalse(TEXT("Inverted counter-input compensates the same recoil"), Recoil->HasActiveRecoil());

    const auto SettleCamera = [Body]
    {
        for (int32 Step = 0; Step < 240; ++Step) Body->Tick(1.f / 60.f);
    };
    Settings->SetFieldOfView(90.f);
    SettleCamera();
    TestEqual(TEXT("Default idle FOV is retained"), Body->FollowCamera->FieldOfView, 90.f, .15f);
    Settings->SetFieldOfView(110.f);
    SettleCamera();
    TestEqual(TEXT("A settled camera notices FOV option changes"), Body->FollowCamera->FieldOfView, 110.f, .15f);
    Body->SetAimState(EPDAimState::Shouldered);
    SettleCamera();
    TestEqual(TEXT("Shouldered FOV uses the option scale"), Body->FollowCamera->FieldOfView, 85.f * 110.f / 90.f, .15f);
    Body->SetAimState(EPDAimState::Aiming);
    SettleCamera();
    TestEqual(TEXT("Aiming FOV uses the option scale"), Body->FollowCamera->FieldOfView, 60.f * 110.f / 90.f, .15f);
    Settings->SetFieldOfView(70.f);
    SettleCamera();
    TestEqual(TEXT("Settled aiming FOV also notices option changes"), Body->FollowCamera->FieldOfView, 60.f * 70.f / 90.f, .15f);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDPlayerMappableOptionsTest, "PADO.Player.Options.KeyBindings",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDPlayerMappableOptionsTest::RunTest(const FString&)
{
    UInputMappingContext* Context = LoadObject<UInputMappingContext>(nullptr,
        TEXT("/Game/PADO/Player/Input/IMC_PADOPlayer.IMC_PADOPlayer"));
    if (!TestNotNull(TEXT("Player mapping context exists"), Context)) return false;
    UEnhancedInputUserSettings* Settings = NewObject<UEnhancedInputUserSettings>();
    FPlayerMappableKeyProfileCreationArgs ProfileArgs;
    ProfileArgs.ProfileType = UEnhancedPlayerMappableKeyProfile::StaticClass();
    ProfileArgs.ProfileStringIdentifier = TEXT("PADO.Options.Automation");
    ProfileArgs.bSetAsCurrentProfile = true;
    UEnhancedPlayerMappableKeyProfile* Profile = Settings->CreateNewKeyProfile(ProfileArgs);
    if (!TestNotNull(TEXT("Isolated key profile exists"), Profile)
        || !TestTrue(TEXT("Player mappings register successfully"), Settings->RegisterInputMappingContext(Context))) return false;
    for (const FName Name : {FName(TEXT("Jump")), FName(TEXT("Sprint")), FName(TEXT("Interact")), FName(TEXT("Attack")),
        FName(TEXT("Reload")), FName(TEXT("Drop")), FName(TEXT("Aim")), FName(TEXT("MoveForward")),
        FName(TEXT("MoveBackward")), FName(TEXT("MoveLeft")), FName(TEXT("MoveRight"))})
    {
        TestNotNull(*FString::Printf(TEXT("Key profile contains %s"), *Name.ToString()), Profile->FindKeyMappingRow(Name));
    }
    const FKeyMappingRow* Aim = Profile->FindKeyMappingRow(TEXT("Aim"));
    if (!TestNotNull(TEXT("Shared Aim row exists"), Aim)) return false;
    TArray<FPlayerKeyMapping> MouseMappings;
    for (const FPlayerKeyMapping& Mapping : Aim->Mappings)
    {
        if (Mapping.GetDefaultKey() == EKeys::RightMouseButton) MouseMappings.Add(Mapping);
    }
    TestEqual(TEXT("Hold and tap share the same Aim row"), MouseMappings.Num(), 2);
    for (const FPlayerKeyMapping& Mapping : MouseMappings)
    {
        FMapPlayerKeyArgs Args;
        Args.MappingName = TEXT("Aim");
        Args.Slot = Mapping.GetSlot();
        Args.HardwareDeviceId = Mapping.GetHardwareDeviceId().HardwareDeviceIdentifier;
        Args.NewKey = EKeys::V;
        FGameplayTagContainer Failures;
        Settings->MapPlayerKey(Args, Failures);
        TestTrue(TEXT("Both Aim slots can be remapped"), Failures.IsEmpty());
    }
    Aim = Profile->FindKeyMappingRow(TEXT("Aim"));
    for (const FPlayerKeyMapping& Mapping : Aim->Mappings)
    {
        if (Mapping.GetDefaultKey() == EKeys::RightMouseButton)
            TestTrue(TEXT("Both mouse Aim slots use the new key"), Mapping.GetCurrentKey() == EKeys::V);
        else
            TestTrue(TEXT("Mouse remapping retains controller defaults"), Mapping.GetCurrentKey() == Mapping.GetDefaultKey());
    }
    return true;
}

#endif
