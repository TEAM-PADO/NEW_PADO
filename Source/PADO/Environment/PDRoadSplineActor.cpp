#include "PDRoadSplineActor.h"

#include "Components/SplineComponent.h"
#include "Components/SplineMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"

namespace
{
    constexpr int32 MaxSegments = 1024; // 실수로 너무 많은 컴포넌트가 생기는 것을 방지
    const FName GeneratedRoadTag(TEXT("RoadSpline.Generated"));
}

APDRoadSplineActor::APDRoadSplineActor()
{
    PrimaryActorTick.bCanEverTick = false;

    USceneComponent* Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
    Root->SetMobility(EComponentMobility::Static);
    SetRootComponent(Root);

    RoadSpline = CreateDefaultSubobject<USplineComponent>(TEXT("RoadSpline"));
    RoadSpline->SetupAttachment(Root);
    RoadSpline->SetMobility(EComponentMobility::Static);
    RoadSpline->bInputSplinePointsToConstructionScript = true;

    RoadSource = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("RoadSource"));
    RoadSource->SetupAttachment(Root);
    RoadSource->SetMobility(EComponentMobility::Static);
    RoadSource->SetVisibility(false);
    RoadSource->SetHiddenInGame(true);
    RoadSource->SetCollisionEnabled(ECollisionEnabled::NoCollision);
}

void APDRoadSplineActor::OnConstruction(const FTransform& Transform)
{
    Super::OnConstruction(Transform);
    BuildRoad();
}

void APDRoadSplineActor::BuildRoad()
{
    // 1. 이전에 만든 구간 제거
    TInlineComponentArray<USplineMeshComponent*> OldSections;
    GetComponents(OldSections);
    for (USplineMeshComponent* Section : OldSections)
    {
        if (Section->ComponentHasTag(GeneratedRoadTag)
            || (Section->CreationMethod == EComponentCreationMethod::UserConstructionScript
                && Section->GetAttachParent() == RoadSpline))
        {
            Section->DestroyComponent();
        }
    }

    UStaticMesh* Mesh = IsValid(RoadSource) ? RoadSource->GetStaticMesh().Get() : nullptr;
    const bool bUseSource = IsValid(Mesh);
    if (!bUseSource)
    {
        Mesh = RoadMesh.Get();
    }
    if (!IsValid(Mesh) || !IsValid(RoadSpline) || RoadSpline->GetNumberOfSplinePoints() < 2)
    {
        return;
    }

    // 2. 메시 크기로 구간 수와 폭 배율 계산
    const FBox MeshBounds = Mesh->GetBoundingBox();
    const FVector MeshSize = MeshBounds.GetSize();
    const FVector SourceScale = bUseSource ? RoadSource->GetRelativeScale3D() : FVector::OneVector;
    if (MeshSize.ContainsNaN() || SourceScale.ContainsNaN() || SourceScale.GetMin() <= UE_KINDA_SMALL_NUMBER
        || !FMath::IsFinite(RoadWidth) || !FMath::IsFinite(SegmentLength) || !FMath::IsFinite(HeightOffset)
        || !FMath::IsFinite(JoinOverlap) || JoinOverlap < 0.0f
        || RoadWidth < 0.0f || SegmentLength < 0.0f
        || (ForwardAxis != ESplineMeshAxis::X && ForwardAxis != ESplineMeshAxis::Y)
        || MeshSize.X < UE_KINDA_SMALL_NUMBER || MeshSize.Y < UE_KINDA_SMALL_NUMBER)
    {
        return;
    }

    const float SplineLength = RoadSpline->GetSplineLength();
    if (SplineLength < UE_KINDA_SMALL_NUMBER)
    {
        return;
    }

    const bool bYForward = ForwardAxis == ESplineMeshAxis::Y;
    const int32 WidthAxis = bYForward ? 0 : 1;
    const float SectionLength = SegmentLength > 0.0f ? SegmentLength : MeshSize[ForwardAxis] * SourceScale[ForwardAxis];
    const int32 SectionCount  = FMath::Clamp(FMath::CeilToInt(SplineLength / SectionLength), 1, MaxSegments);
    const float Step          = SplineLength / SectionCount;      // 실제 구간 길이 (끝이 딱 맞도록)
    // 과도한 겹침으로 구간 대부분이 중복되지 않도록 총 겹침을 구간 길이의 절반 이하로 제한한다.
    const float HalfOverlap = FMath::Min(JoinOverlap * 0.5f, Step * 0.25f);
    const bool bClosedLoop = RoadSpline->IsClosedLoop();
    const auto WrapDistance = [SplineLength](float Distance)
    {
        return FMath::Fmod(Distance + SplineLength, SplineLength);
    };
    const float WidthScale    = RoadWidth > 0.0f ? RoadWidth / MeshSize[WidthAxis] : SourceScale[WidthAxis];
    const FVector2D CrossScale = bYForward ? FVector2D(SourceScale.Z, WidthScale) : FVector2D(WidthScale, SourceScale.Z);
    const FVector2D CrossOffset((bYForward ? 1.0 : -1.0) * MeshBounds.GetCenter()[WidthAxis] * WidthScale, HeightOffset);

    // 3. 구간마다 스플라인 메시를 만들어 시작점~끝점에 연결
    for (int32 SectionIndex = 0; SectionIndex < SectionCount; ++SectionIndex)
    {
        const float StartDist = Step * SectionIndex - ((bClosedLoop || SectionIndex > 0) ? HalfOverlap : 0.0f);
        const float EndDist = Step * (SectionIndex + 1) + ((bClosedLoop || SectionIndex + 1 < SectionCount) ? HalfOverlap : 0.0f);
        const float StartSample = bClosedLoop ? WrapDistance(StartDist) : StartDist;
        const float EndSample = bClosedLoop ? WrapDistance(EndDist) : EndDist;
        const float SpanLength = EndDist - StartDist;

        const FVector Start = RoadSpline->GetLocationAtDistanceAlongSpline(StartSample, ESplineCoordinateSpace::Local);
        const FVector End   = RoadSpline->GetLocationAtDistanceAlongSpline(EndSample, ESplineCoordinateSpace::Local);

        // 접선은 "진행 방향 × 구간 길이"로 맞추면 곡선이 부드럽게 이어진다.
        const FVector StartTangent = RoadSpline->GetDirectionAtDistanceAlongSpline(StartSample, ESplineCoordinateSpace::Local) * SpanLength;
        const FVector EndTangent   = RoadSpline->GetDirectionAtDistanceAlongSpline(EndSample, ESplineCoordinateSpace::Local) * SpanLength;

        USplineMeshComponent* Section = NewObject<USplineMeshComponent>(this);
        Section->CreationMethod = EComponentCreationMethod::UserConstructionScript; // 저장되지 않고 매번 재생성
        Section->ComponentTags.Add(GeneratedRoadTag);
        Section->SetMobility(EComponentMobility::Static);
        Section->SetupAttachment(RoadSpline);
        Section->SetStaticMesh(Mesh);
        if (bUseSource)
        {
            for (int32 MaterialIndex = 0; MaterialIndex < RoadSource->GetNumMaterials(); ++MaterialIndex)
            {
                Section->SetMaterial(MaterialIndex, RoadSource->GetMaterial(MaterialIndex));
            }
        }
        Section->SetForwardAxis(ForwardAxis, false);
        Section->SetSplineUpDir(FVector::UpVector, false);
        Section->SetStartRoll(bYForward ? -HALF_PI : 0.0f, false);
        Section->SetEndRoll(bYForward ? -HALF_PI : 0.0f, false);
        Section->SetStartAndEnd(Start, StartTangent, End, EndTangent, false);
        Section->SetStartScale(CrossScale, false);
        Section->SetEndScale(CrossScale, false);
        Section->SetStartOffset(CrossOffset, false);
        Section->SetEndOffset(CrossOffset, false);
        Section->SetCollisionEnabled(bEnableCollision ? ECollisionEnabled::QueryAndPhysics : ECollisionEnabled::NoCollision);
        Section->RegisterComponent();
        Section->UpdateMesh();
    }
}
