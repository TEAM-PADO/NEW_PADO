#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
#include "Misc/AutomationTest.h"
#include "Tests/PDTestWorldUtils.h"
#include "Traversal/PDTraversalWindow.h"
#include "Traversal/PDTraversalComponent.h"
#include "Traversal/PDTraversalDefinition.h"
#include "Components/BoxComponent.h"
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
    FComponentReference& Frame = Window->AdditionalFrameComponents.AddDefaulted_GetRef();
    Frame.OverrideComponent = Lintel;
    const ACharacter* Character = GetDefault<ATPSCharacterBase>();
    const UPDTraversalDefinition* Profile = GetDefault<UPDTraversalDefinition>();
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
    Window->OpeningSize.Z = 70;
    TestFalse(TEXT("Opening below folded height rejected"), Build(FVector(-60,0,2), FVector::ForwardVector, Plan));
    Window->OpeningSize.Z = 130;
    Window->bOverrideLanding = true;
    Window->LandingOffset = FVector(140,0,-100);
    TestTrue(TEXT("Authored landing finds actual floor"), Build(FVector(-60,0,2), FVector::ForwardVector, Plan));
    TestTrue(TEXT("Authored landing X retained"), FMath::IsNearlyEqual(Plan.BackFloor.X, 140.0));
    AddSolid(FVector(95,0,90), FVector(10,40,90));
    TestFalse(TEXT("An obstacle between exit and authored landing rejects crossing"), Build(FVector(-60,0,2), FVector::ForwardVector, Plan));
    PDTestWorldUtils::DestroyTestWorld(World);
    return true;
}
#endif
