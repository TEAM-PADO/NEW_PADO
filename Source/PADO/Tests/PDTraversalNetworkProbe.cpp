// Development-only, opt-in verification in separate server/client processes.
// No probe runs unless PD.Traversal.Verify is explicitly invoked. Excluded from Shipping.
#if WITH_DEV_AUTOMATION_TESTS
#include "CoreMinimal.h"
#include "AbilitySystemComponent.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimInstance.h"
#include "Components/SkeletalMeshComponent.h"
#include "Containers/Ticker.h"
#include "Engine/Engine.h"
#include "Engine/LocalPlayer.h"
#include "Engine/NetDriver.h"
#include "EngineUtils.h"
#include "EnhancedInputSubsystems.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/WorldSettings.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformProcess.h"
#include "InputAction.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "TPSCharacterBase.h"
#include "TPSCharacterMovementComponent.h"
#include "PADO/Character/PDHealthComponent.h"
#include "PADO/Character/PDPlayerState.h"
#include "PADO/AbilitySystem/Component/PDKnockbackComponent.h"
#include "PADO/AbilitySystem/Tag/PDAbilityGameplayTags.h"
#include "Traversal/PDGA_Traversal.h"
#include "Traversal/PDTraversalComponent.h"
#include "Traversal/PDTraversalDefinition.h"
#include "Components/CapsuleComponent.h"
#include "Components/BoxComponent.h"
#if WITH_EDITOR
#include "Chooser.h"
#include "PoseSearch/PoseSearchDatabase.h"
#include "PoseSearch/PoseSearchDerivedData.h"
#include "UObject/UObjectHash.h"
#endif

namespace PDTraversalNetworkProbe
{
struct FCase
{
    const TCHAR* Name; int32 Lane; float Depth; float Duration;
    bool bCrouch = false, bRecrouchDuringAction = false, bLowCeiling = false, bInterrupt = false;
};
static const FCase Cases[] = {
    {TEXT("ClimbLateJoin"),2,220,35.0f}, {TEXT("Hurdle"),0,50,3.8f},
    {TEXT("Knockback"),0,50,3.8f}, {TEXT("AfterKnockback"),0,50,3.8f},
    {TEXT("DestroyRespawn"),0,50,3.8f}, {TEXT("AfterRespawn"),0,50,3.8f},
    {TEXT("EmptyFallback"),6,0,2.8f},
    {TEXT("CrouchAutoExitHurdle"),0,50,4.4f,true},
    {TEXT("CrouchReenterDuringHurdle"),0,50,4.4f,true,true},
    {TEXT("CrouchLowCeiling"),5,50,3.0f,true,false,true},
    {TEXT("CrouchKnockback"),0,50,4.4f,true,false,false,true},
    {TEXT("Death"),0,50,3.8f} };
static const TCHAR* Header = TEXT("Peer,Index,LocalId,ObservedId,Owner,SeenActive,SeenMontage,Action,Active,ActiveSpecs,Specs,Hands,Ignored,Alive,X,Y,Z,MaxVz,Sequence,CrouchedBeforeJump,StandingActive,Crouched,WantsCrouch,CapsuleHalfHeight,ToggledOffDuringAction,JumpInjected,CeilingPresent,InterruptedActive,ReceivedX,ReceivedY,ReceivedZ,CurrentMontage,RootMotion,MovementTick,WasSimulatingRootMotion\n");

struct FProbe : TSharedFromThis<FProbe>
{
    FString Folder, LateURL, Phase = TEXT("waiting"), SeenMontage;
    int32 Index = -1, Target = -1, SeenAction = 0, Sequence = 0;
    double Started = FPlatformTime::Seconds(), PhaseAt = Started, SampleAt = 0, InputStartedAt = 0;
    bool bSeenActive = false, bActed = false, bTravelled = false, bConfiguredNetwork = false;
    float MaxVz = 0;
    TWeakObjectPtr<UWorld> ConfiguredWorld;
    TWeakObjectPtr<APlayerController> SelectedController;
    bool bIndexesPrepared = false;
    double ActiveStartedAt = 0, CrouchInputStartedAt = 0, ToggleOffStartedAt = 0;
    bool bInputCaseReset = false;
    bool bCrouchedBeforeJump = false, bStandingActive = false, bToggledOffDuringAction = false;
    bool bJumpInjected = false, bInterruptedActive = false;
    TWeakObjectPtr<AActor> CrouchCeiling;

    const FCase* CurrentCase() const
    { return Index >= 0 && Index < UE_ARRAY_COUNT(Cases) ? &Cases[Index] : nullptr; }
    void ClearCaseFixture()
    { if (AActor* Ceiling = CrouchCeiling.Get()) Ceiling->Destroy(); CrouchCeiling.Reset(); }
    void UpdateCaseFixture(UWorld* World, ATPSCharacterBase* Body)
    {
        const FCase* Test = CurrentCase();
        if (!Test || !Test->bLowCeiling) { ClearCaseFixture(); return; }
        // Install the same transient collision fixture in every process only after crouching.
        // The unchanged map ceiling is above the obstacle, not above the starting capsule.
        if (CrouchCeiling.IsValid() || !Body || !Body->bIsCrouched) return;
        FActorSpawnParameters Parameters; Parameters.ObjectFlags |= RF_Transient;
        AActor* Ceiling = World->SpawnActor<AActor>(Parameters);
        if (!Ceiling) return;
        UBoxComponent* Box = NewObject<UBoxComponent>(Ceiling, NAME_None, RF_Transient);
        Ceiling->SetRootComponent(Box);
        Box->SetBoxExtent(FVector(100,150,10));
        Box->SetCollisionProfileName(TEXT("BlockAll"));
        Box->SetWorldLocation(FVector(-130,3000,130));
        Box->SetMobility(EComponentMobility::Static);
        Box->RegisterComponent();
        CrouchCeiling = Ceiling;
    }

    void PrepareEditorIndexes(ATPSCharacterBase* Body)
    {
#if WITH_EDITOR
        if (bIndexesPrepared || !Body) return;
        auto* Traversal = Body->FindComponentByClass<UPDTraversalComponent>();
        auto* Chooser = Traversal && Traversal->Definition ? Traversal->Definition->MontageChooser.Get() : nullptr;
        if (!Chooser) return;
        Chooser->Compile(true);
        TArray<UObject*> Objects; GetObjectsWithOuter(Chooser, Objects, EGetObjectsFlags::IncludeNestedObjects);
        for (UObject* Object : Objects) if (auto* Database = Cast<UPoseSearchDatabase>(Object))
        {
            using namespace UE::PoseSearch;
            FAsyncPoseSearchDatabasesManagement::RequestAsyncBuildIndex(Database,
                ERequestAsyncBuildFlag::NewRequest | ERequestAsyncBuildFlag::WaitForCompletion);
        }
        bIndexesPrepared = true;
#endif
    }

    void Write(const FString& Name, const FString& Value) const
    { FFileHelper::SaveStringToFile(Value, *(Folder / Name)); }
    ATPSCharacterBase* FindBody(UWorld* World) const
    {
        for (TActorIterator<ATPSCharacterBase> It(World); It; ++It)
            if (It->GetPlayerState() && It->GetPlayerState()->GetPlayerId() == Target) return *It;
        return nullptr;
    }
    void SetPhase(const TCHAR* Next)
    {
        Phase = Next; PhaseAt = FPlatformTime::Seconds();
        Write(TEXT("Phase.txt"), FString::Printf(TEXT("%s %d %d %.9f"), Next, Index, Target, PhaseAt));
    }
    bool IsAtCrouchStart(const ATPSCharacterBase* Body) const
    {
        if (!Body || !Body->bIsCrouched || !CurrentCase()) return false;
        if ((Body->HasAuthority() || Body->IsLocallyControlled()) && !Body->GetTPSMovement()->bWantsToCrouch) return false;
        const FCase& Test = Cases[Index];
        const FVector Start(-Test.Depth/2-105, Test.Lane*600,
            Body->GetCapsuleComponent()->GetScaledCapsuleHalfHeight()+2.15);
        return FVector::Dist(Body->GetActorLocation(), Start) < 15.f;
    }
    bool CrouchPeersReady(UWorld* World) const
    {
        if (!IsAtCrouchStart(FindBody(World))) return false;
        int32 Peers = 0;
        for (auto It = World->GetPlayerControllerIterator(); It; ++It)
        {
            const APlayerController* PC = It->Get();
            if (!PC || !PC->PlayerState) continue;
            ++Peers;
            if (!FPaths::FileExists(Folder / FString::Printf(TEXT("CrouchReady_%d_%d.txt"),
                Index, PC->PlayerState->GetPlayerId()))) return false;
        }
        return Peers == 3;
    }
    void ResetObservations()
    {
        bSeenActive = false; SeenMontage.Empty(); SeenAction = Sequence = 0; MaxVz = 0;
        bActed = false; InputStartedAt = 0; bCrouchedBeforeJump = bStandingActive = false;
        bToggledOffDuringAction = bJumpInjected = bInterruptedActive = false; ActiveStartedAt = 0;
        CrouchInputStartedAt = ToggleOffStartedAt = 0; bInputCaseReset = false;
    }
    FString Capture(ATPSCharacterBase* Body, int32 LocalId)
    {
        auto* Traversal = Body ? Body->FindComponentByClass<UPDTraversalComponent>() : nullptr;
        if (!Traversal) return FString();
        const FPDTraversalState State = Traversal->GetTraversalState();
        if (State.bActive)
        { bSeenActive = true; SeenMontage = GetNameSafe(State.Montage); SeenAction = int32(State.Action); Sequence = State.Sequence; }
        if (State.bActive && ActiveStartedAt == 0) ActiveStartedAt = FPlatformTime::Seconds();
        if (Phase == TEXT("settle") && Body->bIsCrouched) bCrouchedBeforeJump = true;
        const float CapsuleHeight = Body->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
        const ACharacter* Defaults = Body->GetClass()->GetDefaultObject<ACharacter>();
        const float StandingHeight = Defaults->GetCapsuleComponent()->GetUnscaledCapsuleHalfHeight()
            * Body->GetCapsuleComponent()->GetShapeScale();
        if (State.bActive && !Body->bIsCrouched && CapsuleHeight >= StandingHeight - 1.f)
            bStandingActive = true;
        MaxVz = FMath::Max(MaxVz, float(Body->GetVelocity().Z));
        int32 Specs = 0, Active = 0, Hands = 0;
        if (UAbilitySystemComponent* ASC = Body->GetAbilitySystemComponent())
        {
            Hands = ASC->GetGameplayTagCount(TAG_PD_State_HandsBlocked);
            for (const FGameplayAbilitySpec& Spec : ASC->GetActivatableAbilities())
                if (Spec.Ability && Spec.Ability->IsA(UPDGA_Traversal::StaticClass())) { ++Specs; Active += Spec.ActiveCount; }
        }
        const FVector P = Body->GetActorLocation();
        const FVector Received = Body->GetReplicatedMovement().Location;
        const UAnimInstance* Anim = Body->GetMesh()->GetAnimInstance();
        return FString::Printf(TEXT("%d,%d,%d,%d,%d,%s,%d,%d,%d,%d,%d,%d,%d,%.3f,%.3f,%.3f,%.3f,%d,%d,%d,%d,%d,%.3f,%d,%d,%d,%d,%.3f,%.3f,%.3f,%s,%d,%d,%d"),
            Index, LocalId, Target, Body->IsLocallyControlled(), bSeenActive, *SeenMontage, SeenAction,
            Traversal->IsTraversing(), Active, Specs, Hands, Body->GetCapsuleComponent()->GetMoveIgnoreComponents().Num(),
            Body->IsAlive(), P.X,P.Y,P.Z,MaxVz,Sequence,
            bCrouchedBeforeJump,bStandingActive,Body->bIsCrouched,Body->GetTPSMovement()->bWantsToCrouch,
            CapsuleHeight,bToggledOffDuringAction,bJumpInjected,CrouchCeiling.IsValid(),bInterruptedActive,
            Received.X,Received.Y,Received.Z,*GetNameSafe(Anim ? Anim->GetCurrentActiveMontage() : nullptr),
            Body->IsPlayingNetworkedRootMotionMontage(),Body->GetTPSMovement()->IsComponentTickEnabled(),Body->GetTPSMovement()->bWasSimulatingRootMotion);
    }
    bool Press(APlayerController* PC, FName ActionProperty, bool bPressed)
    {
        ULocalPlayer* Player = PC ? PC->GetLocalPlayer() : nullptr;
        auto* Input = Player ? Player->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>() : nullptr;
        auto* Property = PC ? FindFProperty<FObjectPropertyBase>(PC->GetClass(), ActionProperty) : nullptr;
        auto* Action = Property ? Cast<UInputAction>(Property->GetObjectPropertyValue_InContainer(PC)) : nullptr;
        if (!Input || !Action) return false;
        // The verification ticker samples at 50 Hz; a held key must persist on every
        // gameplay frame even when the game runs faster than the sampling ticker.
        if (bPressed)
        {
            if (!Input->HasContinuousInputInjectionForAction(Action))
                Input->StartContinuousInputInjectionForAction(Action, FInputActionValue(true), {}, {});
        }
        else Input->StopContinuousInputInjectionForAction(Action);
        return true;
    }
    bool Tick(float)
    {
        const double Now = FPlatformTime::Seconds();
        UWorld* World = nullptr;
        if (GEngine) for (const FWorldContext& Context : GEngine->GetWorldContexts())
            if (Context.WorldType == EWorldType::Game) { World = Context.World(); break; }
        if (!World || !World->HasBegunPlay()) return true;
        if (Now - Started > 210)
        { Write(FString::Printf(TEXT("Timeout_%u.txt"),FPlatformProcess::GetCurrentProcessId()),TEXT("Probe timed out")); FPlatformMisc::RequestExit(false); return false; }
        if (World->GetNetMode() == NM_Standalone && !LateURL.IsEmpty())
        {
            PrepareEditorIndexes(Cast<ATPSCharacterBase>(World->GetFirstPlayerController() ? World->GetFirstPlayerController()->GetPawn() : nullptr));
            Write(TEXT("LateReady.txt"),TEXT("Ready"));
            FString Text; TArray<FString> Parts;
            FFileHelper::LoadFileToString(Text, *(Folder / TEXT("Phase.txt"))); Text.ParseIntoArrayWS(Parts);
            if (!bTravelled && Parts.Num() == 4 && Parts[0] == TEXT("run") && FPaths::FileExists(Folder / TEXT("FirstTraversalStarted.txt")))
                if (APlayerController* PC = World->GetFirstPlayerController()) { bTravelled = true; PC->ClientTravel(LateURL,TRAVEL_Absolute); }
            return true;
        }
        if (World->GetNetMode() != NM_Client && World->GetNetMode() != NM_DedicatedServer) return true;
        if (ConfiguredWorld.Get() != World)
        {
            if (UNetDriver* Driver = World->GetNetDriver())
            { FPacketSimulationSettings Settings; Settings.PktLag = 100; Settings.PktLoss = 2; Driver->SetPacketSimulationSettings(Settings); }
            ConfiguredWorld = World;
        }
        if (World->GetNetMode() == NM_Client)
        {
            APlayerController* PC = World->GetFirstPlayerController();
            // Loading an uncooked map/search index can outlast a short input window.
            // Signal actual possession and ability replication before the server starts.
            if (!PC || !PC->PlayerState || PC->PlayerState->HasAuthority()) return true;
            auto* OwnBody = Cast<ATPSCharacterBase>(PC->GetPawn());
            PrepareEditorIndexes(OwnBody);
            auto* OwnTraversal = OwnBody ? OwnBody->FindComponentByClass<UPDTraversalComponent>() : nullptr;
            if (OwnTraversal && OwnBody->GetAbilitySystemComponent())
                for (const FGameplayAbilitySpec& Spec : OwnBody->GetAbilitySystemComponent()->GetActivatableAbilities())
                    if (Spec.Ability && Spec.Ability->IsA(UPDGA_Traversal::StaticClass()) && Spec.SourceObject.Get() == OwnTraversal)
                    { Write(FString::Printf(TEXT("Ready_%d.txt"),PC->PlayerState->GetPlayerId()),TEXT("Ready")); break; }
            FString Text; TArray<FString> Parts;
            if (!FFileHelper::LoadFileToString(Text, *(Folder / TEXT("Phase.txt")))) return true;
            Text.ParseIntoArrayWS(Parts); if (Parts.Num() != 4) return true;
            const int32 NewIndex = FCString::Atoi(*Parts[1]);
            if (NewIndex != Index) { ClearCaseFixture(); Index = NewIndex; ResetObservations(); }
            Target = FCString::Atoi(*Parts[2]); Phase = Parts[0]; PhaseAt = FCString::Atod(*Parts[3]);
            World->GetWorldSettings()->SetTimeDilation(Index == 0 ? 0.1f : 1.f);
            ATPSCharacterBase* Body = FindBody(World);
            PrepareEditorIndexes(Body);
            if (Body && PC->GetPawn() == Body)
            {
                const FCase* Test = CurrentCase();
                const bool bRunning = Phase == TEXT("run");
                if (!bInputCaseReset)
                {
                    // Establish the fixture's initial intent, then test real press/release events.
                    Body->SetCrouchIntent(false);
                    Body->GetTPSMovement()->UnCrouch();
                    Press(PC, TEXT("CrouchAction"), false);
                    CrouchInputStartedAt = Now;
                    bInputCaseReset = true;
                }
                if (Test && Test->bRecrouchDuringAction && bRunning && !bToggledOffDuringAction
                    && OwnTraversal && OwnTraversal->IsTraversing())
                { bToggledOffDuringAction = true; ToggleOffStartedAt = Now; }
                // Release the first press well before jumping. The crouched posture must persist.
                const double SinceCrouchInput = Now - CrouchInputStartedAt;
                const bool bFirstPress = Test && Test->bCrouch && Phase == TEXT("settle")
                    && SinceCrouchInput >= 0.2 && SinceCrouchInput < 0.55;
                const bool bSecondPress = ToggleOffStartedAt > 0 && Now - ToggleOffStartedAt < 0.15;
                Press(PC, TEXT("CrouchAction"), bFirstPress || bSecondPress);
                if (bRunning && InputStartedAt == 0) InputStartedAt = Now;
                const bool bJumpInput = bRunning && Now - InputStartedAt < 0.12;
                if (Press(PC, TEXT("JumpAction"), bJumpInput) && bJumpInput) bJumpInjected = true;
            }
            UpdateCaseFixture(World, Body);
            if (Now - SampleAt > 0.05)
            {
                const int32 Id = PC && PC->PlayerState ? PC->PlayerState->GetPlayerId() : -1;
                const FString Row = Capture(Body,Id);
                if (!Row.IsEmpty()) Write(FString::Printf(TEXT("Client_%u.csv"),FPlatformProcess::GetCurrentProcessId()), FString(Header)+TEXT("Client,")+Row+TEXT("\n"));
                if (Phase == TEXT("settle") && CurrentCase() && CurrentCase()->bCrouch && IsAtCrouchStart(Body))
                    Write(FString::Printf(TEXT("CrouchReady_%d_%d.txt"),Index,Id), Row);
                if (Phase == TEXT("run") && bSeenActive)
                    Write(FString::Printf(TEXT("ActiveReady_%d_%d.txt"),Index,Id), Row);
                SampleAt = Now;
            }
            if (Phase == TEXT("done")) { FPlatformMisc::RequestExit(false); return false; }
            return true;
        }
        if (Phase == TEXT("waiting"))
        {
            TArray<APlayerController*> Players;
            for (auto It = World->GetPlayerControllerIterator(); It; ++It)
                if (It->Get() && It->Get()->GetPawn() && It->Get()->PlayerState) Players.Add(It->Get());
            if (Players.Num() < 2 || !FPaths::FileExists(Folder / TEXT("LateReady.txt"))) return true;
            for (APlayerController* Player : Players)
                if (!FPaths::FileExists(Folder / FString::Printf(TEXT("Ready_%d.txt"),Player->PlayerState->GetPlayerId()))) return true;
            SelectedController = Players[0]; Target = Players[0]->PlayerState->GetPlayerId(); SetPhase(TEXT("next"));
            PrepareEditorIndexes(Cast<ATPSCharacterBase>(Players[0]->GetPawn()));
        }
        if (Phase == TEXT("next"))
        {
            if (++Index >= UE_ARRAY_COUNT(Cases)) { SetPhase(TEXT("done")); Write(TEXT("Finished.txt"),TEXT("Completed")); return true; }
            ClearCaseFixture(); ResetObservations(); ATPSCharacterBase* Body = FindBody(World); if (!Body) return true;
            // Slow only this fixture's first case so a real travel/handshake can join while climbing.
            World->GetWorldSettings()->SetTimeDilation(Index == 0 ? 0.1f : 1.f);
            for (TActorIterator<ATPSCharacterBase> It(World); It; ++It)
                if (*It != Body && It->GetPlayerState()) It->SetActorLocation(FVector(400 + It->GetPlayerState()->GetPlayerId()%10*100,3600,92.15));
            Body->FindComponentByClass<UPDTraversalComponent>()->CancelTraversal();
            Body->GetTPSMovement()->StopMovementImmediately(); Body->GetTPSMovement()->SetMovementMode(MOVE_Walking);
            Body->SetAimIntent(false); Body->SetSprintIntent(false); Body->SetWalkIntent(false);
            Body->SetCrouchIntent(false); Body->GetTPSMovement()->UnCrouch();
            Body->SetActorLocationAndRotation(FVector(-Cases[Index].Depth/2-105,Cases[Index].Lane*600,
                Body->GetCapsuleComponent()->GetScaledCapsuleHalfHeight()+2.15),FRotator::ZeroRotator,false,nullptr,ETeleportType::TeleportPhysics);
            SetPhase(TEXT("settle"));
        }
        if (Phase == TEXT("settle"))
        {
            ATPSCharacterBase* Body = FindBody(World);
            UpdateCaseFixture(World, Body); Capture(Body,-1);
            // Wall-clock delay alone does not establish an input/replication precondition.
            // Keep the bounded settle until all three peers actually observed crouch at
            // this case's start. Timeout remains a failing test, never a relaxed assertion.
            const bool bReady = !Cases[Index].bCrouch || CrouchPeersReady(World);
            if (Now - PhaseAt > 1.5 && bReady) SetPhase(TEXT("run"));
            else if (Now - PhaseAt > 8.0)
            {
                Write(FString::Printf(TEXT("SetupTimeout_%d.txt"),Index), TEXT("Crouch start was not observed by all peers within 8 seconds"));
                SetPhase(TEXT("run"));
            }
        }
        if (Phase == TEXT("run"))
        {
            for (TActorIterator<ATPSCharacterBase> It(World); It; ++It)
                if (It->GetPlayerState() && It->GetPlayerState()->GetPlayerId() != Target && FMath::Abs(It->GetActorLocation().Y-3600)>10)
                    It->SetActorLocation(FVector(400+It->GetPlayerState()->GetPlayerId()%10*100,3600,92.15));
            ATPSCharacterBase* Body = FindBody(World); UpdateCaseFixture(World, Body); Capture(Body,-1);
            if (Index == 0 && Body && Body->FindComponentByClass<UPDTraversalComponent>()->IsTraversing())
                Write(TEXT("FirstTraversalStarted.txt"),TEXT("Active"));
            const double Elapsed = Now - PhaseAt;
            bool bDeathReady = true;
            if (FCString::Strcmp(Cases[Index].Name,TEXT("Death")) == 0)
                for (auto It = World->GetPlayerControllerIterator(); It; ++It)
                    if (It->Get() && It->Get()->PlayerState
                        && !FPaths::FileExists(Folder / FString::Printf(TEXT("ActiveReady_%d_%d.txt"),Index,It->Get()->PlayerState->GetPlayerId())))
                        bDeathReady = false;
            if (Elapsed > 0.5 && (bDeathReady || Elapsed > 2.0) && !bActed && Body)
            {
                bActed = true;
                if (Index == 2) { FPDKnockbackRequest Request; Request.Direction = -FVector::ForwardVector; Request.HorizontalSpeed=300; Request.VerticalSpeed=300; Body->FindComponentByClass<UPDKnockbackComponent>()->ApplyKnockback(Request); }
                if (Index == 4)
                {
                    APlayerController* PC = SelectedController.Get(); Body->Destroy();
                    if (PC)
                    {
                        if (auto* PS=Cast<APDPlayerState>(PC->PlayerState)) PS->ResetForRespawn();
                        World->GetAuthGameMode()->RestartPlayerAtTransform(PC,FTransform(FRotator::ZeroRotator,FVector(-130,0,92.15)));
                    }
                }
                if (FCString::Strcmp(Cases[Index].Name,TEXT("Death")) == 0) Body->GetHealthComponent()->Kill(nullptr,nullptr);
            }
            if (Cases[Index].bInterrupt && !bInterruptedActive && Body
                && ActiveStartedAt > 0 && Now - ActiveStartedAt > 0.35
                && Body->FindComponentByClass<UPDTraversalComponent>()->IsTraversing())
            {
                bInterruptedActive = true;
                FPDKnockbackRequest Request; Request.Direction = -FVector::ForwardVector;
                Request.HorizontalSpeed = 300; Request.VerticalSpeed = 300;
                Body->FindComponentByClass<UPDKnockbackComponent>()->ApplyKnockback(Request);
            }
            if (Elapsed > Cases[Index].Duration)
            {
                FString Report = FString(Header)+TEXT("Authority,")+Capture(FindBody(World),-1)+TEXT("\n");
                TArray<FString> Files; IFileManager::Get().FindFiles(Files,*(Folder/TEXT("Client_*.csv")),true,false);
                for(const FString& File:Files) { FString Client; FFileHelper::LoadFileToString(Client,*(Folder/File)); int32 End=0; if(Client.FindChar('\n',End)) Report+=Client.Mid(End+1); }
                Write(FString::Printf(TEXT("Case_%d_%s.csv"),Index,Cases[Index].Name),Report);
                SetPhase(TEXT("next"));
            }
        }
        if (Phase == TEXT("done") && Now - PhaseAt > 1) { FPlatformMisc::RequestExit(false); return false; }
        return true;
    }
};
static FAutoConsoleCommand Command(TEXT("PD.Traversal.Verify"),TEXT("Opt-in separate-process traversal verification: <run-label> [late-join-url]"),
    FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
    {
        if (Args.IsEmpty()) return;
        auto Probe = MakeShared<FProbe>();
        Probe->Folder = FPaths::ProjectSavedDir()/TEXT("TraversalNetwork")/FPaths::MakeValidFileName(Args[0]);
        IFileManager::Get().MakeDirectory(*Probe->Folder,true);
        if(Args.Num()>1) Probe->LateURL=Args[1];
        FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Probe](float Delta){return Probe->Tick(Delta);}),0.02f);
    }));
}
#endif
