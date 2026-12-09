#include "PDSearchLightComponent.h"

#include "Components/StaticMeshComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "CollisionQueryParams.h"
#include "Engine/World.h"

const FName UPDSearchLightComponent::BeamColorParameter(TEXT("BeamColor"));
const FName UPDSearchLightComponent::BeamIntensityParameter(TEXT("BeamIntensity"));

UPDSearchLightComponent::UPDSearchLightComponent()
{
	// 방향은 매 프레임 월드 기준으로 정한다. 몸이 돌아도 따라 돌지 않고 바라보는 방향을 따라간다.
	SetUsingAbsoluteRotation(true);
	Mobility = EComponentMobility::Movable;
	IntensityUnits = ELightUnits::Candelas;
	Intensity = 3000.0f;
	InnerConeAngle = 10.0f;
	OuterConeAngle = 18.0f;
	AttenuationRadius = 3000.0f;
	// 움직이는 그림자 조명은 대수만큼 비싸서 기본으로 끈다.
	CastShadows = false;
	// 공중의 빛줄기는 빛줄기 메시가 맡는다. 볼류메트릭 포그 산란은 해상도가 낮고 움직이는 빛에 잔상이 남는다.
	VolumetricScatteringIntensity = 0.0f;
	LightColor = NormalColor.ToFColor(true);
}

FRotator UPDSearchLightComponent::ComputeAimRotation(const FRotator& Look, const FRotator& Offset, const float SweepYawDegrees,
	const float MinPitchDegrees, const float MaxPitchDegrees)
{
	const float Pitch = FRotator::NormalizeAxis(FRotator::NormalizeAxis(Look.Pitch) + Offset.Pitch);
	return FRotator(FMath::Clamp(Pitch, FMath::Min(MinPitchDegrees, MaxPitchDegrees), FMath::Max(MinPitchDegrees, MaxPitchDegrees)),
		FRotator::NormalizeAxis(Look.Yaw + Offset.Yaw + SweepYawDegrees), 0.0f);
}

FTransform UPDSearchLightComponent::ComputeBeamTransform(const float OuterConeAngleDegrees, const float Length, const float WidthScale)
{
	// 원뿔 메시의 꼭짓점(+Z)이 뒤(-X)를 보도록 Pitch 90으로 눕히고, 길이의 절반만큼 앞으로 옮겨 꼭짓점을 빛 위치에 둔다.
	const float SafeLength = FMath::Max(Length, 1.0f);
	const float Radius = FMath::Tan(FMath::DegreesToRadians(FMath::Clamp(OuterConeAngleDegrees, 1.0f, 80.0f)))
		* SafeLength * FMath::Max(WidthScale, 0.01f);
	return FTransform(FRotator(90.0f, 0.0f, 0.0f), FVector(SafeLength * 0.5f, 0.0f, 0.0f),
		FVector(Radius / 50.0f, Radius / 50.0f, SafeLength / 100.0f));
}

UStaticMeshComponent* UPDSearchLightComponent::GetBeam() const
{
	if (UStaticMeshComponent* Cached = CachedBeam.Get(); Cached && Cached->GetAttachParent() == this) return Cached;
	CachedBeam.Reset();
	for (USceneComponent* Child : GetAttachChildren())
	{
		if (UStaticMeshComponent* Mesh = Cast<UStaticMeshComponent>(Child))
		{
			CachedBeam = Mesh;
			return Mesh;
		}
	}
	return nullptr;
}

void UPDSearchLightComponent::UpdateBeamShape()
{
	if (bClipBeamToWalls)
	{
		UpdateClippedBeam();
		return;
	}
	if (UStaticMeshComponent* Beam = GetBeam())
	{
		Beam->SetRelativeTransform(ComputeBeamTransform(OuterConeAngle, BeamLength, BeamWidthScale));
	}
}

void UPDSearchLightComponent::UpdateClippedBeam()
{
	UStaticMeshComponent* Beam = GetBeam();
	if (!Beam) return;
	// 빛줄기는 조명의 크기(액터 스케일)를 따라 커지므로, 월드 길이를 로컬 길이로 바꿔 넣는다.
	const float Scale = FMath::Max(GetComponentScale().X, KINDA_SMALL_NUMBER);
	float WorldLength = BeamLength;
	if (const UWorld* World = GetWorld(); World && World->IsGameWorld())
	{
		const FVector Start = GetComponentLocation();
		const FVector End = Start + GetForwardVector() * BeamLength;
		FCollisionQueryParams Params(SCENE_QUERY_STAT(PDSearchBeamClip), false, GetOwner());
		FHitResult Hit;
		if (World->LineTraceSingleByChannel(Hit, Start, End, ECC_Visibility, Params))
		{
			WorldLength = FMath::Max(Hit.Distance, 10.0f);
		}
	}
	Beam->SetRelativeTransform(ComputeBeamTransform(OuterConeAngle, WorldLength / Scale, BeamWidthScale));
}

void UPDSearchLightComponent::ApplyColor(const FLinearColor& Color)
{
	CurrentColor = Color;
	SetLightColor(Color);
	if (BeamMaterial) BeamMaterial->SetVectorParameterValue(BeamColorParameter, Color);
}

void UPDSearchLightComponent::InitializeSearchLight()
{
	UpdateBeamShape();
	const bool bHasScreen = !IsNetMode(NM_DedicatedServer);
	const bool bShow = bSearchLightEnabled && bHasScreen;
	SetVisibility(bShow);
	UStaticMeshComponent* Beam = GetBeam();
	if (Beam)
	{
		Beam->SetVisibility(bShow && bBeamEnabled);
		// 색과 밝기는 대마다 다르게 바뀌므로 각자 머티리얼 인스턴스를 쓴다. 화면이 없는 서버는 만들지 않는다.
		if (bHasScreen && Beam->GetMaterial(0))
		{
			BeamMaterial = Beam->CreateDynamicMaterialInstance(0);
			if (BeamMaterial) BeamMaterial->SetScalarParameterValue(BeamIntensityParameter, BeamIntensity);
		}
	}
	bAimInitialized = false;
	SweepWeight = 1.0f;
	SweepTime = 0.0f;
	ApplyColor(NormalColor);
}

void UPDSearchLightComponent::UpdateSearchLight(const float DeltaSeconds, const FRotator& Look, const bool bAlert, const bool bActive)
{
	const bool bOn = bSearchLightEnabled && bActive && !IsNetMode(NM_DedicatedServer);
	if (IsVisible() != bOn) SetVisibility(bOn);
	UStaticMeshComponent* Beam = GetBeam();
	const bool bBeamOn = bOn && bBeamEnabled;
	if (Beam && Beam->IsVisible() != bBeamOn) Beam->SetVisibility(bBeamOn);
	if (!bOn) return;

	// 평상시에는 바라보는 방향을 중심으로 좌우로 훑고, 경계 중에는 훑기를 멈추고 한곳을 비춘다.
	SweepWeight = FMath::FInterpConstantTo(SweepWeight, bAlert ? 0.0f : 1.0f, DeltaSeconds, 2.0f);
	SweepTime += DeltaSeconds;
	const float Sweep = FMath::Sin(SweepTime * SweepFrequency * UE_TWO_PI) * SweepYaw * SweepWeight;
	const FRotator Target = ComputeAimRotation(Look, AimOffset, Sweep, MinPitch, MaxPitch);
	AimRotation = !bAimInitialized || TurnSpeed <= 0.0f ? Target : FMath::RInterpTo(AimRotation, Target, DeltaSeconds, TurnSpeed);
	bAimInitialized = true;
	SetWorldRotation(AimRotation);
	if (bClipBeamToWalls && bBeamOn) UpdateClippedBeam();

	const FLinearColor TargetColor = bAlert ? AlertColor : NormalColor;
	const FLinearColor NextColor = ColorInterpSpeed <= 0.0f
		? TargetColor : FMath::CInterpTo(CurrentColor, TargetColor, DeltaSeconds, ColorInterpSpeed);
	// 같은 색을 매 프레임 다시 넣어 렌더 상태를 갱신하지 않는다. 빛줄기도 같은 색이다.
	if (!NextColor.Equals(CurrentColor, 0.001f)) ApplyColor(NextColor);
}
