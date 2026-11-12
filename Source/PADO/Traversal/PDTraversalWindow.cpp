#include "Traversal/PDTraversalWindow.h"
#include "Traversal/PDTraversalComponent.h"
#include "Traversal/PDTraversalDefinition.h"
#include "Components/ArrowComponent.h"
#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "TPSCharacterBase.h"
#if WITH_EDITOR
#include "DrawDebugHelpers.h"
#endif

namespace PDTraversalWindow
{
    const TCHAR* const DefaultMontagePath = TEXT("/Game/PADO/Player/Anims/MHC/GASP/Characters/MHC_Mannequin/Animations/Traversal/Hurdle/AM_M_Neutral_Traversal_Hurdle_1_0_stand_F_V2_Lfoot.AM_M_Neutral_Traversal_Hurdle_1_0_stand_F_V2_Lfoot");
}

APDTraversalWindow::APDTraversalWindow()
{
    TraversalMontage = TSoftObjectPtr<UAnimMontage>(FSoftObjectPath(PDTraversalWindow::DefaultMontagePath));
    USceneComponent* Root = CreateDefaultSubobject<USceneComponent>(TEXT("SillOrigin"));
    SetRootComponent(Root);
    Root->SetMobility(EComponentMobility::Static);
    Opening = CreateDefaultSubobject<UBoxComponent>(TEXT("Opening"));
    Opening->SetupAttachment(Root);
    Opening->SetMobility(EComponentMobility::Static);
    Opening->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Opening->SetGenerateOverlapEvents(false);
    Opening->SetCanEverAffectNavigation(false);
    Opening->SetHiddenInGame(true);
    Opening->SetBoxExtent(OpeningSize * 0.5);
    Opening->SetRelativeLocation(FVector(0, 0, OpeningSize.Z * 0.5));
#if WITH_EDITORONLY_DATA
    PreviewCharacter = ATPSCharacterBase::StaticClass();
    ForwardArrow = CreateEditorOnlyDefaultSubobject<UArrowComponent>(TEXT("ForwardDirection"));
    ReverseArrow = CreateEditorOnlyDefaultSubobject<UArrowComponent>(TEXT("ReverseDirection"));
    for (UArrowComponent* Arrow : {ForwardArrow.Get(), ReverseArrow.Get()})
    {
        if (!Arrow) continue;
        Arrow->SetupAttachment(Root);
        Arrow->SetMobility(EComponentMobility::Static);
        Arrow->SetRelativeLocation(FVector(0, 0, 20));
        Arrow->SetHiddenInGame(true);
    }
    if (ReverseArrow) ReverseArrow->SetRelativeRotation(FRotator(0, 180, 0));
#endif
#if WITH_EDITOR
    bAllowTickBeforeBeginPlay = true;
    PrimaryActorTick.bCanEverTick = true;
    PrimaryActorTick.TickInterval = 0.5f;
#endif
}

bool APDTraversalWindow::HasValidOpening() const
{
    const FVector Scale = GetActorScale3D();
    return !GetActorLocation().ContainsNaN() && !OpeningSize.ContainsNaN() && OpeningSize.GetMin() > 0 && !Scale.ContainsNaN() && Scale.GetMin() > 0
        && FVector::DotProduct(GetActorUpVector(), FVector::UpVector) > 0.999f
        && (!bOverrideLanding || (!LandingOffset.ContainsNaN() && LandingOffset.X > 0));
}

bool APDTraversalWindow::GetLedges(const FVector& Feet, const FVector& Direction, float Radius, float Clearance,
    float Reach, FVector& Front, FVector& Back, bool bRequireAllowedDirection) const
{
    if (!bEnabled || !HasValidOpening()) return false;
    const FVector Size = OpeningSize * GetActorScale3D();
    const FVector Delta = Feet - GetActorLocation();
    const double Along = FVector::DotProduct(Delta, GetActorForwardVector());
    const double Side = Along < -Size.X * 0.5 ? 1.0 : (Along > Size.X * 0.5 ? -1.0 : 0.0);
    const FVector Forward = GetActorForwardVector() * Side;
    const double Across = FVector::DotProduct(Delta, GetActorRightVector());
    if (Side == 0 || (bRequireAllowedDirection && Side < 0 && !bBidirectional) || FVector::DotProduct(Direction, Forward) < 0.5
        || FMath::Abs(Across) > Size.Y * 0.5 - Radius - Clearance) return false;
    Front = GetActorLocation() + GetActorRightVector() * Across - Forward * Size.X * 0.5;
    Back = Front + Forward * Size.X;
    return FVector::DistSquared2D(Feet, Front) <= FMath::Square(double(Reach));
}

FVector APDTraversalWindow::GetLandingTarget(const FVector& Direction) const
{
    FVector Local = LandingOffset;
    Local.X *= FVector::DotProduct(Direction, GetActorForwardVector()) >= 0 ? 1 : -1;
    return GetActorTransform().TransformPosition(Local);
}

UPrimitiveComponent* APDTraversalWindow::GetSpecifiedObstacle() const
{
    return Cast<UPrimitiveComponent>(ObstacleComponent.GetComponent(const_cast<APDTraversalWindow*>(this)));
}

void APDTraversalWindow::GetAdditionalFrameComponents(TArray<TObjectPtr<UPrimitiveComponent>>& Components) const
{
    for (const FComponentReference& Reference : AdditionalFrameComponents)
        Components.AddUnique(Cast<UPrimitiveComponent>(Reference.GetComponent(const_cast<APDTraversalWindow*>(this))));
}

void APDTraversalWindow::BeginPlay()
{
    Super::BeginPlay();
    SetActorTickEnabled(false);
}

void APDTraversalWindow::OnConstruction(const FTransform& Transform)
{
    Super::OnConstruction(Transform);
    Opening->SetBoxExtent(OpeningSize.ComponentMax(FVector(1)) * 0.5);
    Opening->SetRelativeLocation(FVector(0, 0, FMath::Max(1.0, OpeningSize.Z) * 0.5));
#if WITH_EDITOR
    UpdatePreview();
#endif
}

void APDTraversalWindow::RefreshPreview()
{
#if WITH_EDITOR
    UpdatePreview();
#endif
}

#if WITH_EDITOR
void APDTraversalWindow::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    if (GetWorld() && !GetWorld()->IsGameWorld() && IsSelectedInEditor()) UpdatePreview();
}

void APDTraversalWindow::UpdatePreview()
{
    UWorld* World = GetWorld();
    if (!World || World->IsGameWorld() || IsRunningCommandlet()) return;
    const ACharacter* Character = PreviewCharacter ? PreviewCharacter->GetDefaultObject<ACharacter>() : nullptr;
    const UPDTraversalComponent* Traversal = Character ? Character->FindComponentByClass<UPDTraversalComponent>() : nullptr;
    const UPDTraversalDefinition* Profile = PreviewDefinition ? PreviewDefinition.Get()
        : Traversal && Traversal->Definition ? Traversal->Definition.Get() : GetDefault<UPDTraversalDefinition>();
    const UCapsuleComponent* Capsule = Character ? Character->GetCapsuleComponent() : nullptr;
    bool bClear = bEnabled && HasValidOpening() && Capsule
        && FMath::IsFinite(Profile->MaxDrop) && Profile->MaxDrop > 0 && FMath::IsFinite(Profile->Clearance);
    PreviewStatus = !bEnabled ? TEXT("사용 안 함") : TEXT("크기·회전·기준 캐릭터를 확인하세요");
    if (bClear)
    {
        const float Radius = Capsule->GetScaledCapsuleRadius(), HalfHeight = Capsule->GetScaledCapsuleHalfHeight();
        for (int32 Side = 0; Side < (bBidirectional ? 2 : 1); ++Side)
        {
            const FVector Direction = GetActorForwardVector() * (Side == 0 ? 1 : -1);
            FVector Feet = GetActorLocation() - Direction * (OpeningSize.X * GetActorScale3D().X * 0.5 + Radius + Profile->Clearance * 2 + 1);
            FHitResult Floor;
            FCollisionQueryParams Query(SCENE_QUERY_STAT(PDTraversalWindowPreview), false, this);
            const TCHAR* Reason = TEXT("entry-floor");
            FPDTraversalState Plan;
            const bool bSideClear = World->LineTraceSingleByChannel(Floor, Feet + FVector(0,0,OpeningSize.Z * GetActorScale3D().Z + HalfHeight * 2),
                Feet - FVector(0,0,Profile->MaxDrop), Profile->TraceChannel, Query)
                && Character->GetCharacterMovement()->IsWalkable(Floor)
                && UPDTraversalComponent::BuildWindowPlan(this, Character, Profile, Floor.ImpactPoint + FVector(0,0,2),
                    Direction, Radius, HalfHeight, Plan, Reason);
            if (!bSideClear)
            {
                bClear = false;
                const TCHAR* Explanation = Reason;
                for (const auto& Entry : {
                    TPair<const TCHAR*, const TCHAR*>(TEXT("entry-floor"), TEXT("진입 바닥 없음")),
                    {TEXT("window-profile"), TEXT("박스/기준 설정 확인 필요")},
                    {TEXT("window-entry"), TEXT("진입 거리·방향·창문 폭 확인 필요")},
                    {TEXT("window-obstacle"), TEXT("창턱 충돌 부품 없음/움직이는 부품")},
                    {TEXT("window-montage"), TEXT("넘기 몽타주 또는 Root Motion 확인 필요")},
                    {TEXT("window-montage-warp"), TEXT("몽타주의 FrontLedge·BackFloor 워프 구간 확인 필요")},
                    {TEXT("front-room"), TEXT("진입 공간 부족")},
                    {TEXT("top-room"), TEXT("창턱 위 통과 공간 부족")},
                    {TEXT("folded-exit"), TEXT("통과 경로/서 있는 착지 공간 부족")},
                    {TEXT("window-exit"), TEXT("출구 경로/착지 공간 부족")}})
                    if (FCString::Strcmp(Entry.Key, Reason) == 0) { Explanation = Entry.Value; break; }
                PreviewStatus = FString::Printf(TEXT("%s: %s (%s)"), Side == 0 ? TEXT("정방향") : TEXT("역방향"), Explanation, Reason);
                break;
            }
            if (IsSelectedInEditor())
            {
                DrawDebugSphere(World, Plan.FrontLedge, 3, 8, FColor::Cyan, false, 0.6f);
                DrawDebugSphere(World, Plan.BackLedge, 3, 8, FColor::Cyan, false, 0.6f);
                DrawDebugSphere(World, Plan.BackFloor, 3, 8, FColor::Yellow, false, 0.6f);
                DrawDebugLine(World, Plan.FrontLedge, Plan.BackLedge, FColor::Cyan, false, 0.6f);
                DrawDebugLine(World, Plan.BackLedge, Plan.BackFloor, FColor::Yellow, false, 0.6f);
            }
        }
        if (bClear) PreviewStatus = TEXT("지정 경로·넘기 몽타주 검사 통과");
    }
    const FColor Color = !bEnabled ? FColor::Silver : bClear ? FColor::Green : FColor::Red;
    Opening->ShapeColor = Color;
    Opening->MarkRenderStateDirty();
    if (ForwardArrow) ForwardArrow->SetArrowColor(Color);
    if (ReverseArrow)
    {
        ReverseArrow->SetArrowColor(Color);
        ReverseArrow->SetVisibility(bBidirectional);
    }
    if (IsSelectedInEditor()) DrawDebugString(World, GetActorLocation() + FVector(0,0,OpeningSize.Z * GetActorScale3D().Z + 20),
        PreviewStatus, nullptr, Color, 0.6f, true);
}
#endif
