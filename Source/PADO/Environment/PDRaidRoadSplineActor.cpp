#include "PDRaidRoadSplineActor.h"

#include "Components/SplineComponent.h"
#include "Components/SplineMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "PhysicsEngine/BodySetup.h"

#if WITH_EDITOR
#include "MeshDescription.h"
#include "StaticMeshOperations.h"
#endif

DEFINE_LOG_CATEGORY_STATIC(LogPDRaidRoadSpline, Log, All);

namespace
{
    constexpr int32 MaxRaidRoadSegments = 1024; // 실수로 너무 많은 컴포넌트가 생기는 것을 방지
    const FName GeneratedRaidRoadTag(TEXT("RoadSpline.Generated"));
}

APDRaidRoadSplineActor::APDRaidRoadSplineActor()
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

void APDRaidRoadSplineActor::OnConstruction(const FTransform& Transform)
{
    Super::OnConstruction(Transform);
    BuildRoad();
}

UStaticMesh* APDRaidRoadSplineActor::ResolveRotatedSourceMesh(UStaticMesh* SourceMesh, const FTransform& SourceTransform)
{
    if (IsValid(RotatedSourceMesh) && RotationSourceMesh == SourceMesh
        && CachedSourceTransform.Equals(SourceTransform)
        && CachedSourceLightingGuid == SourceMesh->GetLightingGuid())
    {
        return RotatedSourceMesh;
    }

#if WITH_EDITOR
    if (!SourceMesh->IsMeshDescriptionValid(0))
    {
        UE_LOG(LogPDRaidRoadSpline, Warning, TEXT("%s: %s has no editable source geometry for RoadSource rotation."),
            *GetPathName(), *SourceMesh->GetPathName());
        return nullptr;
    }

    // 원본 에셋과 LOD 설정은 보존하고 액터 소유 복사본만 변경한다.
    UStaticMesh* RotatedMesh = DuplicateObject<UStaticMesh>(SourceMesh, this,
        MakeUniqueObjectName(this, UStaticMesh::StaticClass(), TEXT("RotatedRoadSource")));
    RotatedMesh->ClearFlags(RF_Public | RF_Standalone | RF_Transient);
    for (int32 LODIndex = 0; LODIndex < RotatedMesh->GetNumSourceModels(); ++LODIndex)
    {
        FStaticMeshSourceModel& Model = RotatedMesh->GetSourceModel(LODIndex);
        FMeshDescription* Description = RotatedMesh->GetMeshDescription(LODIndex);
        if (Description)
        {
            // 가져오기 배율 → 입력 컴포넌트 배율 → 회전 순서로 적용한다.
            FStaticMeshOperations::ApplyTransform(*Description,
                FTransform(SourceTransform.GetRotation(), FVector::ZeroVector,
                    Model.BuildSettings.BuildScale3D * SourceTransform.GetScale3D()), true);
            RotatedMesh->CommitMeshDescription(LODIndex);
        }
        Model.BuildSettings.BuildScale3D = FVector::OneVector;
    }
    if (FMeshDescription* HiRes = RotatedMesh->GetHiResMeshDescription())
    {
        FStaticMeshOperations::ApplyTransform(*HiRes,
            FTransform(SourceTransform.GetRotation(), FVector::ZeroVector,
                SourceMesh->GetSourceModel(0).BuildSettings.BuildScale3D * SourceTransform.GetScale3D()), true);
        RotatedMesh->CommitHiResMeshDescription();
    }

    // 회전 전 단순 충돌이나 별도 충돌 메시가 남지 않도록 회전한 표면으로 충돌을 만든다.
    RotatedMesh->ComplexCollisionMesh = nullptr;
    RotatedMesh->CreateBodySetup();
    UBodySetup* Body = RotatedMesh->GetBodySetup();
    Body->RemoveSimpleCollision();
    Body->CollisionTraceFlag = CTF_UseComplexAsSimple;
    Body->InvalidatePhysicsData();
    TArray<FText> Errors;
    RotatedMesh->Build(true, &Errors);
    if (!Errors.IsEmpty())
    {
        for (const FText& Error : Errors)
        {
            UE_LOG(LogPDRaidRoadSpline, Warning, TEXT("%s: %s"), *GetPathName(), *Error.ToString());
        }
        return nullptr;
    }

    RotatedSourceMesh = RotatedMesh;
    RotationSourceMesh = SourceMesh;
    CachedSourceTransform = SourceTransform;
    CachedSourceLightingGuid = SourceMesh->GetLightingGuid();
    return RotatedSourceMesh;
#else
    UE_LOG(LogPDRaidRoadSpline, Warning, TEXT("%s: Build and save the rotated road in the editor before cooking."), *GetPathName());
    return nullptr;
#endif
}

void APDRaidRoadSplineActor::BuildRoad()
{
    // 1. 이전에 만든 구간 제거
    TInlineComponentArray<USplineMeshComponent*> OldSections;
    GetComponents(OldSections);
    for (USplineMeshComponent* Section : OldSections)
    {
        if (Section->ComponentHasTag(GeneratedRaidRoadTag)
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

    FVector SourceScale = bUseSource ? RoadSource->GetRelativeScale3D() : FVector::OneVector;
    const FRotator SourceRotation = bUseSource ? RoadSource->GetRelativeRotation() : FRotator::ZeroRotator;
    if (SourceScale.ContainsNaN() || SourceScale.GetMin() <= UE_KINDA_SMALL_NUMBER || SourceRotation.ContainsNaN())
    {
        return;
    }
    if (!SourceRotation.IsNearlyZero())
    {
        Mesh = ResolveRotatedSourceMesh(Mesh, FTransform(SourceRotation, FVector::ZeroVector, SourceScale));
        if (!IsValid(Mesh))
        {
            return;
        }
        // 배율은 회전 전에 형상에 적용했으므로 구간에 중복 적용하지 않는다.
        SourceScale = FVector::OneVector;
    }
    else
    {
        RotatedSourceMesh = nullptr;
        RotationSourceMesh = nullptr;
    }

    // 2. 회전 후 메시 크기로 구간 수와 폭 배율 계산
    const FBox MeshBounds = Mesh->GetBoundingBox();
    const FVector MeshSize = MeshBounds.GetSize();
    if (MeshSize.ContainsNaN() || SourceScale.ContainsNaN() || SourceScale.GetMin() <= UE_KINDA_SMALL_NUMBER
        || !FMath::IsFinite(RoadWidth) || !FMath::IsFinite(SegmentLength) || !FMath::IsFinite(HeightOffset)
        || !FMath::IsFinite(JoinOverlap) || JoinOverlap < 0.0f
        || !FMath::IsFinite(TerrainSegmentLength) || !FMath::IsFinite(TerrainClearance) || !FMath::IsFinite(TerrainTraceDistance)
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
    const UWorld* World = GetWorld();
    const bool bConform = bConformToTerrain && World != nullptr;
    float SectionLength = SegmentLength > 0.0f ? SegmentLength : MeshSize[ForwardAxis] * SourceScale[ForwardAxis];
    if (bConform)
    {
        // 한 구간은 에르미트 곡선 하나로만 휘므로, 언덕을 따라가려면 구간을 짧게 나눠야 한다.
        SectionLength = FMath::Min(SectionLength, FMath::Max(TerrainSegmentLength, 10.0f));
    }
    const int32 SectionCount = FMath::Clamp(FMath::CeilToInt(SplineLength / SectionLength), 1, MaxRaidRoadSegments);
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

    // 지형 맞춤: 스플라인 위치의 높이를 아래 지형 표면으로 교체한다. (다른 도로 액터는 무시)
    FCollisionQueryParams TraceParams(SCENE_QUERY_STAT(PDRaidRoadTerrain), true, this);
    if (bConform)
    {
        for (TActorIterator<APDRaidRoadSplineActor> It(World); It; ++It)
        {
            TraceParams.AddIgnoredActor(*It);
        }
    }
    const FTransform SplineToWorld = RoadSpline->GetComponentTransform();
    const float HalfRoadWidth = MeshSize[WidthAxis] * WidthScale * 0.5f;
    const EPDTerrainFilter ActiveFilter = bConform ? PDTerrainTrace::ResolveFilter(World, TerrainFilter) : TerrainFilter;
    const auto TraceGroundZ = [&](const FVector& WorldPos, float& OutZ)
    {
        // 필터에 맞지 않는 물체(다른 메시 등)는 뚫고 지형만 찾는다.
        double Z = 0.0;
        if (PDTerrainTrace::FindGroundZ(World, WorldPos, TerrainTraceDistance, TerrainTraceChannel, TraceParams,
            ActiveFilter, TerrainTag, Z))
        {
            OutZ = static_cast<float>(Z);
            return true;
        }
        return false;
    };
    struct FRoadSample
    {
        FVector Local;
        float Bank = 0.0f;
    };
    // 폭 방향 좌/중/우 세 곳을 트레이스해, 도로 평면이 세 지점 모두보다 아래로 내려가지 않게 한다.
    const auto SampleRoad = [&](float Distance)
    {
        FRoadSample Sample;
        Sample.Local = RoadSpline->GetLocationAtDistanceAlongSpline(Distance, ESplineCoordinateSpace::Local);
        if (!bConform)
        {
            return Sample;
        }

        FVector WorldPos = SplineToWorld.TransformPosition(Sample.Local);
        const FVector WorldDir = SplineToWorld.TransformVectorNoScale(
            RoadSpline->GetDirectionAtDistanceAlongSpline(Distance, ESplineCoordinateSpace::Local));
        // 셰이더의 BaseXVec = cross(Up, Dir). 양의 roll은 이 오른쪽 면을 내린다.
        const FVector WorldRight = (FVector::UpVector ^ WorldDir).GetSafeNormal();

        float ZCenter = 0.0f, ZLeft = 0.0f, ZRight = 0.0f;
        const bool bCenter = TraceGroundZ(WorldPos, ZCenter);
        const bool bSides = !WorldRight.IsNearlyZero()
            && TraceGroundZ(WorldPos - WorldRight * HalfRoadWidth, ZLeft)
            && TraceGroundZ(WorldPos + WorldRight * HalfRoadWidth, ZRight);

        float GroundZ = 0.0f;
        if (bSides)
        {
            GroundZ = bCenter ? FMath::Max(ZCenter, (ZLeft + ZRight) * 0.5f) : (ZLeft + ZRight) * 0.5f;
            Sample.Bank = -FMath::Atan2(ZRight - ZLeft, HalfRoadWidth * 2.0f);
        }
        else if (bCenter)
        {
            GroundZ = ZCenter;
        }
        else
        {
            return Sample; // 지형을 못 찾으면 스플라인 높이 유지
        }

        WorldPos.Z = GroundZ + TerrainClearance;
        Sample.Local = SplineToWorld.InverseTransformPosition(WorldPos);
        return Sample;
    };
    // 지형 위 앞뒤 점의 차이로 접선을 만들어 경사를 따라 기울어지게 한다.
    const float TangentDelta = FMath::Max(Step * 0.5f, 10.0f);
    const auto SampleDirection = [&](float Distance)
    {
        const FVector Fallback = RoadSpline->GetDirectionAtDistanceAlongSpline(Distance, ESplineCoordinateSpace::Local);
        if (!bConform)
        {
            return Fallback;
        }
        const float Before = bClosedLoop ? WrapDistance(Distance - TangentDelta) : FMath::Max(Distance - TangentDelta, 0.0f);
        const float After = bClosedLoop ? WrapDistance(Distance + TangentDelta) : FMath::Min(Distance + TangentDelta, SplineLength);
        const FVector Delta = SampleRoad(After).Local - SampleRoad(Before).Local;
        return Delta.SizeSquared() > UE_KINDA_SMALL_NUMBER ? Delta.GetSafeNormal() : Fallback;
    };

    // 3. 구간마다 스플라인 메시를 만들어 시작점~끝점에 연결
    for (int32 SectionIndex = 0; SectionIndex < SectionCount; ++SectionIndex)
    {
        const float StartDist = Step * SectionIndex - ((bClosedLoop || SectionIndex > 0) ? HalfOverlap : 0.0f);
        const float EndDist = Step * (SectionIndex + 1) + ((bClosedLoop || SectionIndex + 1 < SectionCount) ? HalfOverlap : 0.0f);
        const float StartSample = bClosedLoop ? WrapDistance(StartDist) : StartDist;
        const float EndSample = bClosedLoop ? WrapDistance(EndDist) : EndDist;
        const float SpanLength = EndDist - StartDist;

        const FRoadSample StartPoint = SampleRoad(StartSample);
        const FRoadSample EndPoint   = SampleRoad(EndSample);
        const FVector Start = StartPoint.Local;
        const FVector End   = EndPoint.Local;

        // 접선은 "진행 방향 × 구간 길이"로 맞추면 곡선이 부드럽게 이어진다.
        const FVector StartTangent = SampleDirection(StartSample) * SpanLength;
        const FVector EndTangent   = SampleDirection(EndSample) * SpanLength;

        USplineMeshComponent* Section = NewObject<USplineMeshComponent>(this, NAME_None, RF_Transactional);
        // 배치된 액터는 패키징 실행 시 OnConstruction을 다시 호출하지 않으므로 구간을 맵에 저장한다.
        AddInstanceComponent(Section);
        Section->ComponentTags.Add(GeneratedRaidRoadTag);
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
        const float BaseRoll = bYForward ? -HALF_PI : 0.0f;
        Section->SetStartRoll(BaseRoll + StartPoint.Bank, false);
        Section->SetEndRoll(BaseRoll + EndPoint.Bank, false);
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
