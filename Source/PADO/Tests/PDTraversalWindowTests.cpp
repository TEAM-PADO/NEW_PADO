#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
#include "Misc/AutomationTest.h"
#include "Tests/PDTestWorldUtils.h"
#include "Traversal/PDTraversalWindow.h"
#include "Traversal/PDTraversalComponent.h"
#include "Traversal/PDTraversalDefinition.h"
#include "Components/BoxComponent.h"
#include "Animation/AnimMontage.h"
#include "TPSCharacterBase.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDTraversalWindowTest, "PADO.Traversal.AuthoredWindow.Geometry",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDTraversalWindowTest::RunTest(const FString& Parameters)
{
    FWorldContext* Context = nullptr;
    UWorld* World = PDTestWorldUtils::CreateTestWorld(Context);
    if (!TestNotNull(TEXT("Transient physics world"), World)) return false;
    auto AddSolid = [&](const FVector& Center, const FVector& Extent)
    {
        AActor* Owner = World->SpawnActor<AActor>();
        UBoxComponent* Box = NewObject<UBoxComponent>(Owner);
        Owner->SetRootComponent(Box);
        Box->SetMobility(EComponentMobility::Static);
        Box->InitBoxExtent(Extent);
        Box->SetWorldLocation(Center);
        Box->SetCollisionObjectType(ECC_WorldStatic);
        Box->SetCollisionResponseToAllChannels(ECR_Block);
        Box->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
        Box->RegisterComponent();
        return Box;
    };
    AddSolid(FVector(0,0,-10), FVector(500,500,10));
    UBoxComponent* Sill = AddSolid(FVector(0,0,50), FVector(15,100,50));
    UBoxComponent* Lintel = AddSolid(FVector(0,0,250), FVector(15,100,20));
    APDTraversalWindow* Window = World->SpawnActor<APDTraversalWindow>(FVector(0,0,100), FRotator::ZeroRotator);
    if (!TestNotNull(TEXT("Window hint"), Window))
    { PDTestWorldUtils::DestroyTestWorld(World); return false; }
    const ACharacter* Character = GetDefault<ATPSCharacterBase>();
    UPDTraversalDefinition* Profile = NewObject<UPDTraversalDefinition>();
    auto Build = [&](const FVector& Feet, const FVector& Direction, FPDTraversalState& Plan)
    {
        const TCHAR* Reason = TEXT("none");
        const bool bResult = UPDTraversalComponent::BuildWindowPlan(Window, Character, Profile, Feet,
            Direction, 30, 90, Plan, Reason);
        if (!bResult) AddInfo(FString::Printf(TEXT("Refused: %s"), Reason));
        return bResult;
    };
    FPDTraversalState Plan;
    TestTrue(TEXT("Opening never blocks movement"), Window->Opening->GetCollisionEnabled() == ECollisionEnabled::NoCollision);
    TestTrue(TEXT("Separate sill/lintel permit folded crossing"), Build(FVector(-60,0,2), FVector::ForwardVector, Plan));
    TestTrue(TEXT("Primary obstacle discovered below authored sill"), Plan.Obstacle == Sill);
    TestTrue(TEXT("Separated lintel is connected without manual component setup"), Plan.WindowFrameComponents.Contains(Lintel));
    TestTrue(TEXT("Authored volume directly supplies a hurdle montage"), Plan.Action == EPDTraversalAction::Hurdle && Plan.Montage && Plan.Montage->HasRootMotion());
    TestTrue(TEXT("Folded clearance retained in execution snapshot"), Plan.bUsesFoldedClearance);
    TestTrue(TEXT("Exit floor is available"), Plan.bHasBackFloor);
    TestTrue(TEXT("Bidirectional crossing"), Build(FVector(60,0,2), -FVector::ForwardVector, Plan));
    Window->bBidirectional = false;
    TestFalse(TEXT("One-way permission rejects reverse crossing"), Build(FVector(60,0,2), -FVector::ForwardVector, Plan));
    FVector Front, Back;
    TestTrue(TEXT("Reverse region still claims automatic detection"), Window->GetLedges(FVector(60,0,2),
        -FVector::ForwardVector, 30, 2, 150, Front, Back, false));
    Window->bBidirectional = true;
    TestFalse(TEXT("Body must fit inside authored width"), Build(FVector(-60,65,2), FVector::ForwardVector, Plan));
    UBoxComponent* LowHeader = AddSolid(FVector(0,0,180), FVector(15,100,10));
    TestFalse(TEXT("Actual headroom below folded height is rejected"), Build(FVector(-60,0,2), FVector::ForwardVector, Plan));
    LowHeader->DestroyComponent();
    Profile->MinHeight = 500;
    Profile->MaxHeight = 600;
    Profile->MaxDepth = 1;
    TestTrue(TEXT("Authored volume bypasses automatic height and depth eligibility"), Build(FVector(-60,0,2), FVector::ForwardVector, Plan));
    Profile->MinHeight = 40;
    Profile->MaxHeight = 250;
    Profile->MaxDepth = 400;
    Window->bOverrideLanding = true;
    Window->LandingOffset = FVector(140,0,-100);
    TestTrue(TEXT("Authored landing finds actual floor"), Build(FVector(-60,0,2), FVector::ForwardVector, Plan));
    TestTrue(TEXT("Authored landing X retained"), FMath::IsNearlyEqual(Plan.BackFloor.X, 140.0));
    AddSolid(FVector(95,0,90), FVector(10,40,90));
    TestFalse(TEXT("An obstacle between exit and authored landing rejects crossing"), Build(FVector(-60,0,2), FVector::ForwardVector, Plan));
    // Reproduce the user's placed region: its bottom is near the floor and it encloses
    // a 70 cm sill, while the top lintel is a separate actor outside the 82 cm region.
    AddSolid(FVector(250,0,35), FVector(15,100,35));
    UBoxComponent* LowWindowLintel = AddSolid(FVector(250,0,210), FVector(15,100,50));
    APDTraversalWindow* LowWindow = World->SpawnActor<APDTraversalWindow>(FVector(250,0,-5), FRotator::ZeroRotator);
    LowWindow->OpeningSize = FVector(29,96,82);
    const TCHAR* Reason = TEXT("none");
    const bool bResolved = UPDTraversalComponent::BuildWindowPlan(LowWindow, Character, Profile, FVector(190,0,2),
        FVector::ForwardVector, 30, 90, Plan, Reason);
    TestTrue(*FString::Printf(TEXT("Floor-based region resolves actual sill and prescribed montage (%s)"), Reason), bResolved);
    TestTrue(TEXT("Resolved sill height is 70, rather than region bottom -5"), FMath::IsNearlyEqual(Plan.FrontLedge.Z, 70.0));
    TestTrue(TEXT("Lintel outside the region's height is included for folded playback"), Plan.WindowFrameComponents.Contains(LowWindowLintel));
    const TSoftObjectPtr<UAnimMontage> SavedMontage = LowWindow->TraversalMontage;
    LowWindow->TraversalMontage = nullptr;
    TestFalse(TEXT("Missing prescribed motion cannot report a ready route"), UPDTraversalComponent::BuildWindowPlan(
        LowWindow, Character, Profile, FVector(190,0,2), FVector::ForwardVector, 30, 90, Plan, Reason));
    LowWindow->TraversalMontage = SavedMontage;
    // Reproduce the placed box in L_Test_KIC: 3.7 cm off its wall, so one wall face lies outside the box.
    // Using the box face as the exit would put the standing landing capsule 1.2 cm into the wall.
    AddSolid(FVector(-250,0,35), FVector(14,100,35));
    AddSolid(FVector(-250,0,210), FVector(14,100,50));
    APDTraversalWindow* OffsetWindow = World->SpawnActor<APDTraversalWindow>(FVector(-253.7,0,-5), FRotator::ZeroRotator);
    OffsetWindow->OpeningSize = FVector(29,96,82);
    auto BuildOffset = [&](const FVector& Feet, const FVector& Direction)
    {
        const bool bResult = UPDTraversalComponent::BuildWindowPlan(OffsetWindow, Character, Profile, Feet, Direction, 30, 90, Plan, Reason);
        if (!bResult) AddInfo(FString::Printf(TEXT("Offset box refused: %s"), Reason));
        return bResult;
    };
    TestTrue(TEXT("Box offset from its wall allows the forward crossing"), BuildOffset(FVector(-310,0,2), FVector::ForwardVector));
    TestTrue(TEXT("Forward front ledge uses the wall's actual face"), FMath::IsNearlyEqual(Plan.FrontLedge.X, -264.0, 0.1));
    TestTrue(TEXT("Forward back ledge uses the wall's actual face"), FMath::IsNearlyEqual(Plan.BackLedge.X, -236.0, 0.1));
    TestTrue(TEXT("Box offset from its wall allows the reverse crossing"), BuildOffset(FVector(-195,0,2), -FVector::ForwardVector));
    TestTrue(TEXT("Reverse front ledge uses the wall's actual face"), FMath::IsNearlyEqual(Plan.FrontLedge.X, -236.0, 0.1));
    TestTrue(TEXT("Reverse back ledge uses the wall's actual face"), FMath::IsNearlyEqual(Plan.BackLedge.X, -264.0, 0.1));
    PDTestWorldUtils::DestroyTestWorld(World);
    return true;
}
#endif
