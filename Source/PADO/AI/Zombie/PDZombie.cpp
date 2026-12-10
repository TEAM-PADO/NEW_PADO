#include "PDZombie.h"

#include "PDZombieController.h"
#include "PDZombieStatsData.h"
#include "PDZombieCorpseComponent.h"
#include "PDZombieProjectile.h"
#include "PDZombieBalanceData.h"
#include "Camera/PlayerCameraManager.h"
#include "Kismet/GameplayStatics.h"
#include "PADO/AbilitySystem/Attribute/PDHealthAttributeSet.h"
#include "PADO/AbilitySystem/Component/PDAbilitySystemComponent.h"
#include "PADO/AbilitySystem/Effect/PDGE_Damage.h"
#include "PADO/AI/Raider/PDRaiderStatsComponent.h"
#include "PADO/Character/PDHealthComponent.h"
#include "PADO/Item/Component/PDHeldItemComponent.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimSequence.h"
#include "PDZombieSubsystem.h"
#include "Sound/SoundConcurrency.h"
#include "Components/AudioComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "Engine/OverlapResult.h"
#include "EngineUtils.h"
#include "HAL/IConsoleManager.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "Net/UnrealNetwork.h"
#include "TimerManager.h"

DEFINE_LOG_CATEGORY_STATIC(LogPDZombieAttack, Log, All);

namespace PDZombieAnimationRules
{
	/** 화면 밖 애니메이션 갱신 방식(거리)을 다시 정하는 간격. */
	constexpr float OffscreenCheckInterval = 0.5f;
}

namespace PDZombieThrowRules
{
	/** 시야 검사 및 손이 없는 모델의 발사 기준점. */
	constexpr float OriginForward = 40.0f;
	constexpr float OriginHeightScale = 0.6f;
	const FName HandBones[] = {TEXT("hand_l"), TEXT("hand_r")};
	const FName PalmEndBones[] = {TEXT("middle_01_l"), TEXT("middle_01_r")};
}

// 좀비 시체는 열 수 없다(아이템 없음): 공통 시체 컴포넌트 자리를 상호작용하지 않는 좀비용으로 바꾼다.
APDZombie::APDZombie(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer.SetDefaultSubobjectClass<UPDZombieCorpseComponent>(TEXT("CorpseLoot")))
{
	bReplicates = true;
	// 공격 중 몸을 표적·판정 방향으로 천천히 돌릴 때 쓴다(Tick). 성능: 공격 중(서버)에만 켠다(SetAttackState).
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = false;
	AIControllerClass = APDZombieController::StaticClass();
	AutoPossessAI = EAutoPossessAI::PlacedInWorldOrSpawned;
	bUseControllerRotationYaw = false;
	UCharacterMovementComponent* Movement = GetCharacterMovement();
	Movement->bOrientRotationToMovement = true;
	Movement->bUseControllerDesiredRotation = false;
	// 몸이 이동 방향을 늦게 따라가면 옆·뒤로 미끄러지듯 걷는다(400에서 확인). 회전은 빠르게 두고 기울기로 자연스럽게 보인다.
	// 실제 값은 밸런스 데이터 '이동 중 회전 속도'(ApplyWalkSpeed). 여기는 데이터를 읽기 전 기본값.
	Movement->RotationRate = FRotator(0.0f, 540.0f, 0.0f);
	// 경로 이동에도 가속·감속을 써서 추적(400)과 배회(60) 속도가 약 0.4초에 걸쳐 바뀌게 한다. 이동 동작도 함께 자연스럽게 섞인다.
	// 감속은 마찰 없이 일정하게 해 속도가 갑자기 꺾이지 않게 한다. 공격 중에는 AttackBrakingDeceleration으로 줄이고, 후딜에 관성처럼 밀리며 선다.
	Movement->GetNavMovementProperties()->bUseAccelerationForPaths = true;
	Movement->MaxAcceleration = 900.0f;
	Movement->BrakingDecelerationWalking = 900.0f;
	Movement->bUseSeparateBrakingFriction = true;
	Movement->BrakingFriction = 0.0f;
	// 성능: 서 있는 좀비는 매 프레임 바닥을 다시 찾지 않는다(움직이기 시작하면 다시 찾음).
	Movement->bAlwaysCheckFloor = false;
	// 플레이어 몸처럼 카메라를 막지 않는다. 막으면 좀비가 붙을 때 플레이어 카메라 암이 걸려 갑자기 당겨진다.
	GetCapsuleComponent()->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
	GetMesh()->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
	// 성능: 멀리·작게 보이면 애니메이션 갱신을 줄이고(URO), 화면 밖에서는 몽타주만 갱신한다(전용 서버 기준).
	// 소리를 내는 기기는 BeginPlay에서 자세 갱신까지 켠다. 사망 래그돌 때는 체력 컴포넌트가 다시 바꾼다.
	GetMesh()->bEnableUpdateRateOptimizations = true;
	// URO가 보간하는 프레임에는 물리 뼈(피격 판정용)·경계 갱신을 건너뛴다(먼 좀비만 해당, 판정은 평가 프레임마다 맞춰짐).
	GetMesh()->bSkipKinematicUpdateWhenInterpolating = true;
	GetMesh()->bSkipBoundsUpdateWhenInterpolating = true;
	GetMesh()->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::OnlyTickMontagesWhenNotRendered;
	// 좀비가 많아도 대역폭을 아끼도록 복제 빈도를 낮춘다. 공격 상태·목소리 상태는 바뀔 때 바로 보낸다(ForceNetUpdate).
	SetNetUpdateFrequency(30.0f);
	SetMinNetUpdateFrequency(5.0f);

	VoiceAudio = CreateDefaultSubobject<UAudioComponent>(TEXT("VoiceAudio"));
	VoiceAudio->SetupAttachment(GetRootComponent());
	VoiceAudio->bAutoActivate = false;
}


void APDZombie::BeginPlay()
{
	if (HomeLocation.IsZero()) HomeLocation = GetActorLocation();
	// 좀비는 아이템을 들지 않는다. 공통 손 아이템 컴포넌트가 사람 모델의 손 소켓(HandItem)을 찾지 못해 BeginPlay에서 경고를 남기지 않도록
	// 컴포넌트의 BeginPlay(Super 안) 전에 좀비 몸의 오른손 뼈를 알려 준다. 뼈가 없는 모델이면 그대로 둔다(경고만 남음).
	if (UPDHeldItemComponent* HeldItems = GetHeldItemComponent())
	{
		HeldItems->ConfigureAttachment(GetMesh(), PDZombieThrowRules::HandBones[1]);
	}
	Super::BeginPlay();
	if (UPDHealthComponent* Health = GetHealthComponent())
	{
		Health->OnLifeStateChanged.AddDynamic(this, &ThisClass::HandleLifeStateChanged);
		Health->OnRagdollStarted.AddUObject(this, &ThisClass::HandleRagdollStarted);
		// 초기 복제로 사망이 BeginPlay보다 먼저 끝난 경우도 정리한다.
		if (Health->IsDead()) HandleLifeStateChanged(EPDLifeState::Dead, EPDLifeState::Dead);
	}
	if (HasAuthority())
	{
		ApplyMaxHealth();
		SetMovementPace(false);
		if (const UPDAbilitySystemComponent* ASC = GetPDAbilitySystemComponent())
		{
			if (const UPDHealthAttributeSet* HealthSet = ASC->GetSet<UPDHealthAttributeSet>())
			{
				DamagedHandle = HealthSet->OnDamaged.AddUObject(this, &ThisClass::HandleDamaged);
			}
		}
		if (UPDZombieSubsystem* Zombies = UPDZombieSubsystem::Get(this)) Zombies->Register(*this);
#if WITH_EDITOR
		StatsEditedHandle = UPDZombieStatsData::OnEdited.AddUObject(this, &ThisClass::HandleStatsEdited);
#endif
	}
	// 화면 밖 좀비도 가까우면 이동 애니메이션의 발소리 알림이 나도록 자세 갱신을 하고(뼈 갱신은 건너뜀),
	// 멀면 몽타주만 갱신한다(좀비 밸런스 데이터 '화면 밖 애니메이션 갱신 거리'). 소리를 내지 않는 전용 서버는 항상 몽타주만(생성자 기본값).
	// 이미 죽은 채 들어온 시체(늦은 접속 등)는 위에서 사망 처리를 마쳤으므로 반복 확인을 시작하지 않는다(사망하면 HandleLifeStateChanged가 멈춤).
	if (GetNetMode() != NM_DedicatedServer && IsAlive())
	{
		UpdateOffscreenAnimation();
		GetWorldTimerManager().SetTimer(OffscreenAnimationTimer, this, &ThisClass::UpdateOffscreenAnimation,
			PDZombieAnimationRules::OffscreenCheckInterval, true, FMath::FRandRange(0.0f, PDZombieAnimationRules::OffscreenCheckInterval));
		// 동시 재생 제한에 밀려 시작하지 못한 목소리는 종료 알림이 없어 다시 예약되지 않으므로 가끔 확인한다(좀비마다 시점을 흩뜨림).
		if (VoiceRetrySeconds > 0.0f)
		{
			GetWorldTimerManager().SetTimer(VoiceRetryTimer, this, &ThisClass::RetryVoice, VoiceRetrySeconds, true,
				FMath::FRandRange(0.0f, VoiceRetrySeconds));
		}
	}
	EnsureVoiceSetup();
	UpdateVoice();
}

void APDZombie::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!HasAuthority()) return;
	// 회전 동작으로 도는 동안은 그 동작의 회전 곡선이 몸 방향을 정한다(던지기 준비 초반 포함).
	if (IsTurning())
	{
		TickTurn();
		return;
	}
	if (!IsAttacking()) return;
	// 준비 동작 동안은 걸어가며 표적 쪽으로 일정 속도로 돈다(가까이에서 옆으로 빠지면 못 따라온다). 후딜에는 판정 방향을 유지한다.
	// 공격 중에는 이동 방향 회전을 꺼 두므로 몸 방향은 여기서만 정한다. 회전은 이동 복제로 클라이언트에 전달된다.
	FVector Facing = AttackState.LockedDirection;
	if (AttackState.Phase == EPDZombieAttackPhase::Windup && AttackTarget.IsValid())
	{
		const FVector ToTarget = (AttackTarget->GetActorLocation() - GetActorLocation()).GetSafeNormal2D();
		if (!ToTarget.IsNearlyZero()) Facing = ToTarget;
	}
	// 걸으며 던질 때: 준비 중엔 가는 방향에서 표적 쪽으로 정해진 각도까지만 돌고(나머지는 애님이 가슴을 돌림), 후딜엔 다시 가는 방향을 본다.
	// 다 멈췄으면 서서 던질 때와 같다.
	const FVector Move = GetVelocity().GetSafeNormal2D();
	if (IsThrowingWhileMoving() && !Move.IsNearlyZero() &&
		GetVelocity().SizeSquared2D() >= FMath::Square(GetStats().ThrowWhileMovingMinSpeed * 0.5f))
	{
		const float MoveYaw = Move.Rotation().Yaw;
		const float Yaw = AttackState.Phase == EPDZombieAttackPhase::Windup
			? ComputeWalkingThrowYaw(MoveYaw, Facing.Rotation().Yaw, GetStats().ThrowMaxStrafeDegrees) : MoveYaw;
		Facing = FRotator(0.0f, Yaw, 0.0f).Vector();
	}
	const FRotator Current = GetActorRotation();
	const FRotator Target(0.0f, Facing.Rotation().Yaw, 0.0f);
	if (!Current.Equals(Target, 0.5f))
	{
		SetActorRotation(FMath::RInterpConstantTo(Current, Target, DeltaSeconds, GetStats().AttackTurnRateDegrees));
	}
}

void APDZombie::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
#if WITH_EDITOR
	UPDZombieStatsData::OnEdited.Remove(StatsEditedHandle);
#endif
	if (DamagedHandle.IsValid())
	{
		if (const UPDAbilitySystemComponent* ASC = GetPDAbilitySystemComponent())
		{
			if (const UPDHealthAttributeSet* HealthSet = ASC->GetSet<UPDHealthAttributeSet>())
			{
				HealthSet->OnDamaged.Remove(DamagedHandle);
			}
		}
	}
	GetWorldTimerManager().ClearTimer(AttackTimer);
	GetWorldTimerManager().ClearTimer(VoiceTimer);
	GetWorldTimerManager().ClearTimer(VoiceRetryTimer);
	GetWorldTimerManager().ClearTimer(OffscreenAnimationTimer);
	if (UPDZombieSubsystem* Zombies = UPDZombieSubsystem::Get(this)) Zombies->Unregister(*this);
	Super::EndPlay(EndPlayReason);
}

void APDZombie::HandleDamaged(const FPDDamageEvent& Event)
{
	if (!HasAuthority() || Event.Damage <= 0.0f || Event.OldHealth <= 0.0f) return;
	const APlayerState* AttackerState = Cast<APlayerState>(Event.Instigator);
	const AActor* Attacker = AttackerState ? AttackerState->GetPawn() : Cast<APawn>(Event.Instigator);
	// 피격 반응(상체 튕김·사망 방향)은 폭발·치명타를 포함한 모든 피해에 쓴다. 폭발은 폭발 위치에서 멀어지는 쪽.
	// 치명타에서도 기록해야 사망 래그돌이 그 방향으로 쓰러지므로 생존 확인보다 먼저 한다.
	const AActor* HitSource = Event.IsExplosion() && Event.EffectCauser ? Event.EffectCauser : (Attacker ? Attacker : Event.EffectCauser);
	RecordHitReaction(HitSource);
	if (Event.NewHealth <= 0.0f || !IsAlive() || Event.IsExplosion()) return;
	if (!IsValidAttackTarget(Attacker)) return;
	if (APDZombieController* AI = GetController<APDZombieController>())
	{
		AI->NoticeDamageSource(*Attacker, true);
	}
}

void APDZombie::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(APDZombie, AttackState);
	DOREPLIFETIME(APDZombie, bVoiceAgitated);
	DOREPLIFETIME(APDZombie, LookTarget);
	DOREPLIFETIME(APDZombie, HitReaction);
	DOREPLIFETIME(APDZombie, TurnState);
	DOREPLIFETIME(APDZombie, bSweepingSearchArea);
}

float APDZombie::GetYawDeltaTo(const FVector& Direction) const
{
	const FVector Flat = Direction.GetSafeNormal2D();
	if (Flat.IsNearlyZero()) return 0.0f;
	return FMath::Abs(FMath::FindDeltaAngleDegrees(GetActorRotation().Yaw, Flat.Rotation().Yaw));
}

bool APDZombie::TurnInPlaceStep(const FVector& Direction, const float DeltaSeconds)
{
	const FVector Flat = Direction.GetSafeNormal2D();
	if (!HasAuthority() || Flat.IsNearlyZero()) return true;
	const FRotator Target(0.0f, Flat.Rotation().Yaw, 0.0f);
	if (GetYawDeltaTo(Flat) > GetStats().TurnInPlaceFacingTolerance)
	{
		SetActorRotation(FMath::RInterpConstantTo(GetActorRotation(), Target, DeltaSeconds, GetStats().TurnInPlaceDegreesPerSecond));
	}
	return GetYawDeltaTo(Flat) <= GetStats().TurnInPlaceFacingTolerance;
}

namespace PDZombieTurnRules
{
	/** 회전 동작의 루트 회전을 읽는 간격. */
	constexpr float SampleSeconds = 1.0f / 30.0f;
	/** 이 비율만큼 돌았으면 '거의 다 돌았다'(재생 속도를 정하는 기준), '다 돌았다'(회전 종료)로 본다. */
	constexpr float MostlyTurnedRatio = 0.9f;
	constexpr float TurnedRatio = 0.98f;
	constexpr float BlendInSeconds = 0.15f;
	constexpr float BlendOutSeconds = 0.25f;
}

int32 APDZombie::PickTurnAnim(const TArray<float>& ClipAngles, const float DeltaYaw)
{
	int32 Best = INDEX_NONE;
	float BestDifference = TNumericLimits<float>::Max();
	for (int32 Index = 0; Index < ClipAngles.Num(); ++Index)
	{
		// 도는 방향이 같은 동작만 쓴다(각도 0인 동작은 회전 동작이 아니다).
		if (ClipAngles[Index] * DeltaYaw <= 0.0f) continue;
		const float Difference = FMath::Abs(FMath::Abs(ClipAngles[Index]) - FMath::Abs(DeltaYaw));
		if (Difference < BestDifference)
		{
			BestDifference = Difference;
			Best = Index;
		}
	}
	return Best;
}

const TArray<TSharedRef<const APDZombie::FTurnClip>>& APDZombie::GetTurnClips()
{
	if (bTurnClipsCached) return TurnClips;
	bTurnClipsCached = true;
	TurnClips.Reset(TurnAnims.Num());
	for (const TObjectPtr<UAnimSequence>& Anim : TurnAnims) TurnClips.Add(GetSharedTurnClip(Anim.Get()));
	return TurnClips;
}

TSharedRef<const APDZombie::FTurnClip> APDZombie::GetSharedTurnClip(const UAnimSequence* Anim)
{
	static const TSharedRef<const FTurnClip> Empty = MakeShared<FTurnClip>();
	if (!IsValid(Anim)) return Empty;
	// 성능: 결과는 동작 에셋에만 달려 있어 좀비마다 1/30초 간격으로 루트 모션을 다시 읽지 않고 프로세스에서 한 번만 읽는다(첫 회전 끊김 방지).
	// 약한 키라 에셋을 다시 불러오면 새 에셋으로 다시 읽고, 사라진 에셋의 결과는 새로 읽을 때 지운다(게임 스레드에서만 쓴다).
	static TMap<TWeakObjectPtr<const UAnimSequence>, TSharedRef<const FTurnClip>> Cache;
	const TWeakObjectPtr<const UAnimSequence> Key(Anim);
	if (const TSharedRef<const FTurnClip>* Found = Cache.Find(Key)) return *Found;
	for (auto It = Cache.CreateIterator(); It; ++It)
	{
		if (!It.Key().IsValid()) It.RemoveCurrent();
	}
	const TSharedRef<FTurnClip> Shared = MakeShared<FTurnClip>();
	FTurnClip& Clip = *Shared;
	// 180° 동작도 방향을 잃지 않게 짧은 구간의 회전을 이어 더한다.
	const float Length = Anim->GetPlayLength();
	const int32 Steps = FMath::Max(1, FMath::CeilToInt(Length / PDZombieTurnRules::SampleSeconds));
	Clip.Yaw.Add(0.0f);
	for (int32 Step = 1; Step <= Steps; ++Step)
	{
		const double From = FMath::Min<double>(Length, (Step - 1) * PDZombieTurnRules::SampleSeconds);
		const double To = FMath::Min<double>(Length, Step * PDZombieTurnRules::SampleSeconds);
		const FTransform Delta = Anim->ExtractRootMotionFromRange(From, To, FAnimExtractContext());
		Clip.Yaw.Add(Clip.Yaw.Last() + FRotator::NormalizeAxis(Delta.Rotator().Yaw));
	}
	Clip.Angle = Clip.Yaw.Last();
	Clip.MostlyTurnedSeconds = Length;
	Clip.TurnedSeconds = Length;
	bool bMostly = false;
	for (int32 Step = 0; Step < Clip.Yaw.Num() && !FMath::IsNearlyZero(Clip.Angle); ++Step)
	{
		const float Ratio = Clip.Yaw[Step] / Clip.Angle;
		if (!bMostly && Ratio >= PDZombieTurnRules::MostlyTurnedRatio)
		{
			bMostly = true;
			Clip.MostlyTurnedSeconds = Step * PDZombieTurnRules::SampleSeconds;
		}
		if (Ratio >= PDZombieTurnRules::TurnedRatio)
		{
			Clip.TurnedSeconds = Step * PDZombieTurnRules::SampleSeconds;
			break;
		}
	}
	const TSharedRef<const FTurnClip> Result = Shared;
	Cache.Add(Key, Result);
	return Result;
}

bool APDZombie::StartTurn(const FVector& Direction, const float MaxSeconds)
{
	const FVector Flat = Direction.GetSafeNormal2D();
	if (!HasAuthority() || !IsAlive() || Flat.IsNearlyZero() || TurnAnims.IsEmpty()) return false;
	const float DeltaYaw = FMath::FindDeltaAngleDegrees(GetActorRotation().Yaw, Flat.Rotation().Yaw);
	if (FMath::Abs(DeltaYaw) < TurnAnimMinAngle) return false;
	const TArray<TSharedRef<const FTurnClip>>& Clips = GetTurnClips();
	TArray<float> Angles;
	for (const TSharedRef<const FTurnClip>& Clip : Clips) Angles.Add(Clip->Angle);
	const int32 Index = PickTurnAnim(Angles, DeltaYaw);
	if (Index == INDEX_NONE) return false;
	// 몸이 거의 다 도는 시각이 정한 시간 안에 오도록 필요한 만큼만 빠르게 재생한다.
	const float Limit = MaxSeconds > 0.0f ? MaxSeconds : TurnAnimMaxSeconds;
	const float PlayRate = FMath::Clamp(Clips[Index]->MostlyTurnedSeconds / FMath::Max(0.05f, Limit), 1.0f, TurnAnimMaxPlayRate);
	TurnState.bActive = true;
	TurnState.AnimIndex = static_cast<uint8>(Index);
	TurnState.StartYaw = GetActorRotation().Yaw;
	TurnState.DeltaYaw = DeltaYaw;
	TurnState.StartServerTime = GetServerTime();
	TurnState.PlayRate = PlayRate;
	SetActorTickEnabled(true);
	PresentTurnState();
	ForceNetUpdate();
	return true;
}

void APDZombie::TickTurn()
{
	const TArray<TSharedRef<const FTurnClip>>& Clips = GetTurnClips();
	if (!Clips.IsValidIndex(TurnState.AnimIndex) || FMath::IsNearlyZero(Clips[TurnState.AnimIndex]->Angle))
	{
		CancelTurn();
		return;
	}
	const FTurnClip& Clip = *Clips[TurnState.AnimIndex];
	const float ClipTime = FMath::Max(0.0f, GetServerTime() - TurnState.StartServerTime) * TurnState.PlayRate;
	const float Position = ClipTime / PDZombieTurnRules::SampleSeconds;
	const int32 Step = FMath::Clamp(FMath::FloorToInt(Position), 0, Clip.Yaw.Num() - 1);
	const int32 Next = FMath::Min(Step + 1, Clip.Yaw.Num() - 1);
	const float ClipYaw = FMath::Lerp(Clip.Yaw[Step], Clip.Yaw[Next], FMath::Clamp(Position - Step, 0.0f, 1.0f));
	const bool bDone = ClipTime >= Clip.TurnedSeconds;
	// 동작이 도는 비율만큼 실제로 돌 각도를 돈다(동작 각도와 조금 달라도 발이 거의 맞는다). 끝에는 정확한 방향으로 맞춘다.
	const float Alpha = bDone ? 1.0f : FMath::Clamp(ClipYaw / Clip.Angle, 0.0f, 1.0f);
	SetActorRotation(FRotator(0.0f, TurnState.StartYaw + TurnState.DeltaYaw * Alpha, 0.0f));
	if (bDone) CancelTurn();
}

void APDZombie::CancelTurn()
{
	if (!HasAuthority() || !TurnState.bActive) return;
	// 몸 회전만 끝낸다. 재생 중인 동작의 마무리 자세는 이어지고, 걷거나 공격을 시작하면 풀린다.
	TurnState.bActive = false;
	if (!IsAttacking()) SetActorTickEnabled(false);
	ForceNetUpdate();
}

void APDZombie::OnRep_TurnState()
{
	PresentTurnState();
}

void APDZombie::PresentTurnState()
{
	if (!TurnState.bActive || GetNetMode() == NM_DedicatedServer || !TurnAnims.IsValidIndex(TurnState.AnimIndex)) return;
	UAnimSequence* Anim = TurnAnims[TurnState.AnimIndex];
	UAnimInstance* AnimInstance = GetMesh() ? GetMesh()->GetAnimInstance() : nullptr;
	if (!IsValid(Anim) || !AnimInstance) return;
	const float StartAt = FMath::Max(0.0f, GetServerTime() - TurnState.StartServerTime) * TurnState.PlayRate;
	if (StartAt >= Anim->GetPlayLength()) return;
	TurnMontage = AnimInstance->PlaySlotAnimationAsDynamicMontage(Anim, TurnSlotName, PDZombieTurnRules::BlendInSeconds,
		PDZombieTurnRules::BlendOutSeconds, TurnState.PlayRate, 1, -1.0f, StartAt);
}

void APDZombie::SetLookTarget(AActor* Actor, const FVector& Location, const bool bActive)
{
	if (!HasAuthority()) return;
	FPDZombieLookTarget NewTarget;
	NewTarget.bActive = bActive && (IsValid(Actor) || !Location.IsZero());
	NewTarget.Actor = NewTarget.bActive ? Actor : nullptr;
	NewTarget.Location = NewTarget.bActive && !IsValid(Actor) ? Location : FVector::ZeroVector;
	if (NewTarget == LookTarget) return;
	LookTarget = NewTarget;
}

bool APDZombie::GetLookAtLocation(FVector& OutLocation) const
{
	if (!LookTarget.bActive) return false;
	if (const APawn* Pawn = Cast<APawn>(LookTarget.Actor.Get()))
	{
		OutLocation = Pawn->GetPawnViewLocation();
		return true;
	}
	if (const AActor* Actor = LookTarget.Actor.Get())
	{
		OutLocation = Actor->GetActorLocation();
		return true;
	}
	// 표적 액터가 아직 복제되지 않았거나 사라졌으면 단서 위치만 쓴다.
	if (LookTarget.Location.IsZero()) return false;
	OutLocation = LookTarget.Location;
	return true;
}

void APDZombie::RecordHitReaction(const AActor* Source)
{
	if (!HasAuthority() || !IsValid(Source)) return;
	FVector Away = (GetActorLocation() - Source->GetActorLocation()).GetSafeNormal2D();
	if (Away.IsNearlyZero()) Away = -GetActorForwardVector().GetSafeNormal2D();
	HitReaction.Direction = Away;
	HitReaction.ServerTime = GetServerTime();
	++HitReaction.Sequence;
	// 피격은 바로 보여야 하므로 다음 복제 주기를 기다리지 않는다.
	ForceNetUpdate();
}

void APDZombie::HandleRagdollStarted()
{
	const UPDHealthComponent* Health = GetHealthComponent();
	USkeletalMeshComponent* Body = Health ? Health->GetRagdollMesh() : nullptr;
	if (!Body || !Health->IsDead() || HitReaction.ServerTime < 0.0f) return;
	if (GetServerTime() - HitReaction.ServerTime > DeathImpulseWindowSeconds) return;
	// 마지막으로 맞은 방향으로 쓰러진다. 질량과 관계없이 같은 속도 변화를 준다.
	Body->AddImpulse(FVector(HitReaction.Direction) * DeathImpulseSpeed, NAME_None, true);
}

void APDZombie::ApplyMaxHealth()
{
	if (bHealthApplied || !IsAlive()) return;
	UPDAbilitySystemComponent* ASC = GetPDAbilitySystemComponent();
	if (!ASC || !ASC->GetSet<UPDHealthAttributeSet>()) return;
	const float MaxHealth = GetStats().MaxHealth * SpawnHealthScale;
	ASC->SetNumericAttributeBase(UPDHealthAttributeSet::GetMaxHealthAttribute(), MaxHealth);
	ASC->SetNumericAttributeBase(UPDHealthAttributeSet::GetHealthAttribute(), MaxHealth);
	bHealthApplied = true;
}

const UPDZombieStatsData& APDZombie::GetStats() const
{
	return Stats ? *Stats : *GetDefault<UPDZombieStatsData>();
}

#if WITH_EDITOR
void APDZombie::HandleStatsEdited(const UPDZombieStatsData& Edited)
{
	if (&Edited != &GetStats() || !HasAuthority() || !IsAlive()) return;
	// PIE 중 기획 조정: 최대 체력은 지금 체력 비율을 유지해 바꾸고, 이동 속도는 지금 단계로 다시 적용한다.
	if (UPDAbilitySystemComponent* ASC = GetPDAbilitySystemComponent(); ASC && ASC->GetSet<UPDHealthAttributeSet>())
	{
		const float OldMax = ASC->GetNumericAttribute(UPDHealthAttributeSet::GetMaxHealthAttribute());
		const float Ratio = OldMax > 0.0f ? ASC->GetNumericAttribute(UPDHealthAttributeSet::GetHealthAttribute()) / OldMax : 1.0f;
		const float MaxHealth = Edited.MaxHealth * SpawnHealthScale * GetStatsHealthMultiplier();
		ASC->SetNumericAttributeBase(UPDHealthAttributeSet::GetMaxHealthAttribute(), MaxHealth);
		ASC->SetNumericAttributeBase(UPDHealthAttributeSet::GetHealthAttribute(), FMath::Max(1.0f, MaxHealth * Ratio));
	}
	ApplyWalkSpeed();
}
#endif

void APDZombie::GetAttackMontageTiming(const FPDZombieAttackAnim& Anim, float& OutStartSeconds, float& OutPlayRate) const
{
	OutStartSeconds = 0.0f;
	OutPlayRate = 1.0f;
	const float Windup = GetCurrentWindupSeconds();
	if (Anim.StrikeSeconds <= 0.0f || Windup <= 0.0f) return;
	if (Windup < Anim.StrikeSeconds)
	{
		// 앞부분(팔을 드는 동작)을 건너뛰어 원래 속도를 유지한다.
		OutStartSeconds = Anim.StrikeSeconds - Windup;
	}
	else
	{
		OutPlayRate = Anim.StrikeSeconds / Windup;
	}
}

float APDZombie::GetCurrentWindupSeconds() const
{
	return AttackState.bThrow ? GetStats().ThrowWindupSeconds : GetStats().WindupSeconds;
}

const TArray<FPDZombieAttackAnim>& APDZombie::GetCurrentAttackAnims() const
{
	return AttackState.bThrow && ThrowAnims.Num() > 0 ? ThrowAnims : AttackAnims;
}

int32 APDZombie::PickAttackAnimIndex(const int32 Count)
{
	if (Count <= 1) return 0;
	int32 Index = 0;
	if (LastAttackAnimIndex >= 0 && LastAttackAnimIndex < Count)
	{
		// 직전 동작을 뺀 나머지 중에서 고른다.
		Index = FMath::RandRange(0, Count - 2);
		if (Index >= LastAttackAnimIndex) ++Index;
	}
	else
	{
		Index = FMath::RandRange(0, Count - 1);
	}
	LastAttackAnimIndex = Index;
	return Index;
}

const FPDZombieAttackAnim* APDZombie::GetCurrentAttackAnim() const
{
	const TArray<FPDZombieAttackAnim>& Anims = GetCurrentAttackAnims();
	if (Anims.IsValidIndex(AttackState.AnimIndex)) return &Anims[AttackState.AnimIndex];
	return Anims.Num() > 0 ? &Anims[0] : nullptr;
}

void APDZombie::EndAttackMontage()
{
	const FPDZombieAttackAnim* Anim = GetCurrentAttackAnim();
	UAnimInstance* AnimInstance = GetMesh() ? GetMesh()->GetAnimInstance() : nullptr;
	// 동작이 빈 항목이면 멈추지 않는다(Montage_Stop에 null을 주면 회전·들기 동작까지 모든 몽타주가 멈춘다).
	if (Anim && IsValid(Anim->Montage) && AnimInstance) AnimInstance->Montage_Stop(GetStats().AttackEndBlendSeconds, Anim->Montage);
}

bool APDZombie::IsAtHome() const
{
	return FVector::DistSquared2D(GetActorLocation(), HomeLocation) <= FMath::Square(GetStats().HomeAcceptanceRadius);
}

void APDZombie::SetMovementPace(const bool bChasing, const bool bSearching, const bool bInvestigating)
{
	bSweepingSearchArea = bSearching && !bChasing;
	Pace = bChasing ? EPace::Chase : (bSearching ? EPace::Search : (bInvestigating ? EPace::Investigate : EPace::Walk));
	ApplyWalkSpeed();
}

float APDZombie::GetPaceSpeed() const
{
	const UPDZombieStatsData& Values = GetStats();
	switch (Pace)
	{
	case EPace::Chase: return Values.ChaseSpeed;
	case EPace::Search: return Values.SearchSpeed;
	case EPace::Investigate: return Values.InvestigateSpeed;
	default: return Values.WalkSpeed;
	}
}

void APDZombie::ApplyWalkSpeed()
{
	float Speed = GetPaceSpeed();
	if (IsAttacking())
	{
		Speed *= AttackState.bThrow ? (AttackState.bWhileMoving ? GetStats().ThrowMoveSpeedScale : 0.0f) : GetStats().AttackMoveSpeedScale;
	}
	GetCharacterMovement()->MaxWalkSpeed = Speed * GetMoveSpeedScale();
	// 이동 중 회전 속도도 데이터 값(밸런스 데이터를 PIE 중 고치면 HandleStatsEdited가 여기를 다시 부른다).
	GetCharacterMovement()->RotationRate = FRotator(0.0f, GetStats().MoveTurnRateDegrees, 0.0f);
}

void APDZombie::SetVoiceAgitated(const bool bAgitated)
{
	if (!HasAuthority() || bVoiceAgitated == bAgitated) return;
	bVoiceAgitated = bAgitated;
	ForceNetUpdate();
	UpdateVoice();
}

void APDZombie::OnRep_VoiceAgitated()
{
	UpdateVoice();
}

void APDZombie::EnsureVoiceSetup()
{
	if (bVoiceSetUp || !VoiceAudio) return;
	bVoiceSetUp = true;
	// 가까운 몇 마리만 목소리를 내고 넘치면 먼 것부터 끈다(동시 재생 제한 에셋). 재생을 시작하기 전에 넣어야 적용된다.
	if (VoiceConcurrency) VoiceAudio->ConcurrencySet.Add(VoiceConcurrency);
	VoiceAudio->OnAudioFinished.AddUniqueDynamic(this, &ThisClass::HandleVoiceFinished);
	VoiceAudio->SetVolumeMultiplier(VoiceVolume);
}

void APDZombie::UpdateVoice()
{
	if (GetNetMode() == NM_DedicatedServer || !VoiceAudio || !IsAlive()) return;
	// 클라이언트는 복제된 흥분 상태가 BeginPlay보다 먼저 와 여기서 처음 소리를 낼 수 있다. 설정을 먼저 마친다.
	EnsureVoiceSetup();
	GetWorldTimerManager().ClearTimer(VoiceTimer);
	USoundBase* Voice = bVoiceAgitated ? ChaseVoice.Get() : IdleVoice.Get();
	const bool bPlaying = VoiceAudio->IsPlaying() && !bVoiceFadingOut;
	if (bPlaying && VoiceAudio->Sound == Voice) return;
	if (!bVoiceAgitated && (bVoiceFadingOut || (bPlaying && VoiceCalmFadeSeconds > 0.0f)))
	{
		// 가라앉을 때는 하울링을 바로 끊지 않고 줄인다. 다 줄면 HandleVoiceFinished가 대기 목소리를 키우며 시작한다.
		if (!bVoiceFadingOut)
		{
			bVoiceFadingOut = true;
			VoiceAudio->FadeOut(VoiceCalmFadeSeconds, 0.0f);
		}
		return;
	}
	// 흥분하면(줄이던 중이어도) 하울링을 바로 낸다. 딸깍 소리만 막을 만큼 짧게 키운다.
	bVoiceFadingOut = false;
	VoiceAudio->Stop();
	if (!Voice) return;
	VoiceAudio->SetSound(Voice);
	VoiceAudio->SetVolumeMultiplier(bVoiceAgitated ? VoiceVolume : IdleVoiceVolume);
	VoiceAudio->FadeIn(bVoiceAgitated ? VoiceAlertFadeInSeconds : VoiceIdleFadeInSeconds);
}

void APDZombie::HandleVoiceFinished()
{
	// 재생 종료 알림은 이 컴포넌트의 모든 재생이 끝났을 때만 온다(바꿔 튼 직후의 이전 소리 종료로는 오지 않는다).
	if (!IsAlive() || VoiceAudio->IsPlaying()) return;
	if (bVoiceFadingOut)
	{
		bVoiceFadingOut = false;
		UpdateVoice();
		return;
	}
	// 반복하지 않는 소리(예: 10초짜리 신음)가 끝나면 잠시 쉬었다 다시 낸다.
	const float Delay = FMath::FRandRange(VoiceRepeatDelayMin, FMath::Max(VoiceRepeatDelayMin, VoiceRepeatDelayMax));
	GetWorldTimerManager().SetTimer(VoiceTimer, this, &ThisClass::UpdateVoice, Delay, false);
}

void APDZombie::RetryVoice()
{
	// 재생 종료 알림은 시작하지 못한 소리(동시 재생 제한에 밀림)에는 오지 않아 다음 목소리 예약이 끊긴다. 조용히 남은 좀비만 다시 낸다.
	if (!IsAlive() || !VoiceAudio || bVoiceFadingOut || GetWorldTimerManager().IsTimerActive(VoiceTimer) || VoiceAudio->IsPlaying()) return;
	UpdateVoice();
}

void APDZombie::PlayDeathVoice()
{
	if (GetNetMode() == NM_DedicatedServer || !VoiceAudio) return;
	EnsureVoiceSetup();
	GetWorldTimerManager().ClearTimer(VoiceTimer);
	GetWorldTimerManager().ClearTimer(VoiceRetryTimer);
	bVoiceFadingOut = false;
	VoiceAudio->Stop();
	if (!DeathVoice) return;
	VoiceAudio->SetSound(DeathVoice);
	VoiceAudio->SetVolumeMultiplier(DeathVoiceVolume);
	VoiceAudio->Play();
}

float APDZombie::GetSurfaceDistance2D(const AActor* Other) const
{
	if (!IsValid(Other)) return TNumericLimits<float>::Max();
	float OtherRadius = 0.0f;
	float OtherHalfHeight = 0.0f;
	Other->GetSimpleCollisionCylinder(OtherRadius, OtherHalfHeight);
	const float Center = FVector::Dist2D(GetActorLocation(), Other->GetActorLocation());
	return FMath::Max(0.0f, Center - GetCapsuleComponent()->GetScaledCapsuleRadius() - OtherRadius);
}

bool APDZombie::IsValidAttackTarget(const AActor* Target) const
{
	// 다운된 플레이어에게 새 공격을 시작하지 않아 소생할 틈을 둔다.
	const APDCharacterBase* Character = Cast<APDCharacterBase>(Target);
	return Character && Character != this && Character->IsAlive()
		&& (Character->IsPlayerControlled() || UPDRaiderStatsComponent::IsRaider(Character));
}

bool APDZombie::HasClearLine(const AActor* Target) const
{
	FCollisionQueryParams Params(SCENE_QUERY_STAT(PDZombieMelee), false, this);
	Params.AddIgnoredActor(Target);
	FHitResult Hit;
	return !GetWorld()->LineTraceSingleByChannel(Hit, GetActorLocation(), Target->GetActorLocation(), ECC_Visibility, Params);
}

bool APDZombie::CanSenseCloseTarget(const AActor* Target) const
{
	if (!IsValid(Target) || GetStats().CloseAwarenessRange <= 0.0f || !IsAlive()) return false;
	if (GetSurfaceDistance2D(Target) > GetStats().CloseAwarenessRange) return false;
	// 위아래 층이나 벽 너머는 바로 곁이어도 모른다.
	if (FMath::Abs(Target->GetActorLocation().Z - GetActorLocation().Z) > GetStats().MaxAttackHeightDifference) return false;
	return HasClearLine(Target);
}

bool APDZombie::CanStartAttack(const AActor* Target) const
{
	if (!HasAuthority() || !IsAlive() || IsAttacking() || !IsValidAttackTarget(Target)) return false;
	if (FMath::Abs(Target->GetActorLocation().Z - GetActorLocation().Z) > GetStats().MaxAttackHeightDifference) return false;
	return GetSurfaceDistance2D(Target) <= GetAttackStartDistance(Target) && HasClearLine(Target);
}

float APDZombie::GetAttackStartDistance(const AActor* Target) const
{
	// 다가오던 좀비는 준비 동작 동안 공격 이동 속도로 계속 따라간다. 그동안 줄어들 거리만큼 일찍 시작해 타격 순간 시작 거리 근처에 오게 한다.
	// 표적이 멀어지는 속도는 빼서(기본 이동으로 도망치면 거의 붙은 뒤에 휘두름) 멀리서 헛휘두르지 않게 한다.
	// 다가오는 표적은 서 있는 것으로 보아 너무 먼 곳에서 시작하지 않는다.
	const FVector ToTarget = (Target->GetActorLocation() - GetActorLocation()).GetSafeNormal2D();
	const float ZombieClosing = FMath::Max(0.0f, static_cast<float>(FVector::DotProduct(GetVelocity(), ToTarget)));
	const float TargetAway = FMath::Max(0.0f, static_cast<float>(FVector::DotProduct(Target->GetVelocity(), ToTarget)));
	const float WindupMoveSpeed = GetCharacterMovement()->MaxWalkSpeed * GetStats().AttackMoveSpeedScale;
	const float Closing = FMath::Max(0.0f, FMath::Min(ZombieClosing, WindupMoveSpeed) - TargetAway);
	return GetStats().AttackStartRange + Closing * GetStats().WindupSeconds;
}

bool APDZombie::StartAttack(AActor* Target)
{
	if (!CanStartAttack(Target)) return false;
	FVector Direction = (Target->GetActorLocation() - GetActorLocation()).GetSafeNormal2D();
	if (Direction.IsNearlyZero()) Direction = GetActorForwardVector().GetSafeNormal2D();
	// 준비 동안 공격 태스크가 표적을 따라 걷게 하고, 몸은 Tick에서 표적 쪽으로 돈다. 판정 방향은 타격 순간 정한다.
	AttackTarget = Target;
	AttackState.bThrow = false;
	AttackState.bWhileMoving = false;
	AttackState.AnimIndex = static_cast<uint8>(PickAttackAnimIndex(AttackAnims.Num()));
	// 팩 공격 동작이 대부분 왼손이라 반반 확률로 좌우를 뒤집는다(ABP Mirror 노드).
	AttackState.bMirrored = FMath::RandBool();
	SetAttackState(EPDZombieAttackPhase::Windup, Direction);
	GetWorldTimerManager().SetTimer(AttackTimer, this, &ThisClass::FinishWindup, GetStats().WindupSeconds, false);
	return true;
}

void APDZombie::FinishWindup()
{
	if (!HasAuthority() || !IsAlive() || AttackState.Phase != EPDZombieAttackPhase::Windup)
	{
		CancelAttack();
		return;
	}
	CancelTurn();
	// 지금 바라보는 방향으로 휘두른다. 몸이 다 돌지 못했으면 옆으로 빠진 대상은 맞지 않는다.
	const FVector StrikeDirection = GetActorForwardVector().GetSafeNormal2D();
	if (!StrikeDirection.IsNearlyZero()) AttackState.LockedDirection = StrikeDirection;
	float Recovery = GetStats().RecoverySeconds;
	if (AttackState.bThrow)
	{
		ThrowProjectile();
		NextThrowTime = GetWorld()->GetTimeSeconds() + GetStats().ThrowCooldownSeconds;
		Recovery = GetStats().ThrowRecoverySeconds;
	}
	else
	{
		ApplyStrike();
	}
	SetAttackState(EPDZombieAttackPhase::Recovery, AttackState.LockedDirection);
	// 후딜이 0이면 한 프레임에 준비 → 후딜 → 끝이 되어 클라이언트가 준비 → 끝(끊긴 공격)으로 받고 휘두르던 동작을 멈춘다. 최소 후딜을 둔다.
	Recovery = FMath::Max(Recovery, MinAttackRecoverySeconds);
	if (Recovery <= 0.0f)
	{
		FinishRecovery();
		return;
	}
	GetWorldTimerManager().SetTimer(AttackTimer, this, &ThisClass::FinishRecovery, Recovery, false);
}

FVector APDZombie::GetThrowOrigin() const
{
	return GetThrowOrigin(GetActorLocation(), GetActorForwardVector());
}

FVector APDZombie::GetThrowOrigin(const FVector& Position, const FVector& Forward) const
{
	const float HalfHeight = GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	return Position + Forward * PDZombieThrowRules::OriginForward + FVector(0.0, 0.0, HalfHeight * PDZombieThrowRules::OriginHeightScale);
}

static TOptional<FVector> FindThrowPalmLocation(USkeletalMeshComponent* Body, const FPDZombieAttackAnim* Anim, const bool bRightHand)
{
	UAnimInstance* AnimInstance = Body ? Body->GetAnimInstance() : nullptr;
	const int32 HandIndex = bRightHand ? 1 : 0;
	const FName Hand = PDZombieThrowRules::HandBones[HandIndex];
	if (!AnimInstance || !Body->GetSkeletalMeshAsset() || !Body->DoesSocketExist(Hand)) return {};

	// Sample the authored release frame even if the server timer and montage tick ran in different frames.
	if (Anim && IsValid(Anim->Montage) && Anim->StrikeSeconds > 0.0f && AnimInstance->Montage_IsActive(Anim->Montage))
	{
		AnimInstance->Montage_SetPosition(Anim->Montage, FMath::Min(Anim->StrikeSeconds, Anim->Montage->GetPlayLength()));
	}
	TGuardValue<EVisibilityBasedAnimTickOption> TickOption(Body->VisibilityBasedAnimTickOption,
		EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones);
	const bool bUseUpdateRateOptimizations = Body->bEnableUpdateRateOptimizations;
	Body->bEnableUpdateRateOptimizations = false;
	Body->TickAnimation(0.0f, false);
	Body->RefreshBoneTransforms();
	Body->bEnableUpdateRateOptimizations = bUseUpdateRateOptimizations;

	const FVector Wrist = Body->GetSocketLocation(Hand);
	const FName PalmEnd = PDZombieThrowRules::PalmEndBones[HandIndex];
	return Body->DoesSocketExist(PalmEnd) ? FMath::Lerp(Wrist, Body->GetSocketLocation(PalmEnd), 0.55) : Wrist;
}

bool APDZombie::IsInThrowRange(const AActor* Target, const FVector& Position) const
{
	const UPDZombieStatsData& Values = GetStats();
	if (!Values.bCanThrow || !IsValidAttackTarget(Target)) return false;
	const FVector TargetLocation = Target->GetActorLocation();
	if (FVector::DistSquared(Position, TargetLocation) > FMath::Square(Values.ThrowMaxRange)) return false;
	// 근접 공격이 닿지 않는 높이(지붕 위 등)면 거리와 관계없이 던지고, 같은 높이면 최소 거리 밖에서만 던진다(가까우면 쫓아가 근접 공격).
	if (FMath::Abs(TargetLocation.Z - Position.Z) > Values.MaxAttackHeightDifference || Values.ThrowMinRange <= 0.0f) return true;
	const double MinCenterDistance = Values.ThrowMinRange + GetCapsuleComponent()->GetScaledCapsuleRadius() +
		Target->GetSimpleCollisionRadius();
	return FVector::DistSquared2D(Position, TargetLocation) >= FMath::Square(MinCenterDistance);
}

bool APDZombie::HasClearThrowLine(const AActor& Target, const FVector& Position, const FVector& Origin) const
{
	FCollisionQueryParams Params(SCENE_QUERY_STAT(PDZombieThrow), false, this);
	Params.AddIgnoredActor(&Target);
	return !GetWorld()->LineTraceTestByChannel(Position, Origin, ECC_Visibility, Params) &&
		!GetWorld()->LineTraceTestByChannel(Origin, Target.GetActorLocation(), ECC_Visibility, Params);
}

bool APDZombie::CanThrowAt(const AActor* Target) const
{
	const FVector Position = GetActorLocation();
	return IsInThrowRange(Target, Position) && HasClearThrowLine(*Target, Position, GetThrowOrigin());
}

bool APDZombie::CanThrowFrom(const AActor* Target, const FVector& Position) const
{
	if (!IsInThrowRange(Target, Position)) return false;
	const FVector Forward = (Target->GetActorLocation() - Position).GetSafeNormal2D();
	return HasClearThrowLine(*Target, Position, GetThrowOrigin(Position, Forward));
}

bool APDZombie::ShouldHoldToThrow(const AActor* Target) const
{
	return GetStats().bCanThrow && IsValid(Target) &&
		FMath::Abs(Target->GetActorLocation().Z - GetActorLocation().Z) > GetStats().MaxAttackHeightDifference && CanThrowAt(Target);
}

bool APDZombie::CanStartThrow(const AActor* Target) const
{
	if (!HasAuthority() || !IsAlive() || IsAttacking()) return false;
	return GetWorld()->GetTimeSeconds() >= NextThrowTime && CanThrowAt(Target);
}

bool APDZombie::StartThrow(AActor* Target, const bool bAllowWhileMoving)
{
	if (!CanStartThrow(Target)) return false;
	FVector Direction = (Target->GetActorLocation() - GetActorLocation()).GetSafeNormal2D();
	if (Direction.IsNearlyZero()) Direction = GetActorForwardVector().GetSafeNormal2D();
	// 준비 동안 Tick이 몸을 표적 쪽으로 돌린다. 겨누는 위치는 손을 놓는 순간 정한다(그 사이 움직이면 빗나간다).
	AttackTarget = Target;
	// The current throw montages swing left before mirroring. Alternate consecutive throws.
	AttackState.bMirrored = AttackState.bThrow && !AttackState.bMirrored;
	AttackState.bThrow = true;
	// 걷던 중이면 멈추지도 제자리에서 돌지도 않는다. 추적 태스크가 이동을 이어 가고 속도만 줄인다(ApplyWalkSpeed).
	AttackState.bWhileMoving = bAllowWhileMoving && ShouldThrowWhileMoving();
	AttackState.AnimIndex = static_cast<uint8>(PickAttackAnimIndex(GetCurrentAttackAnims().Num()));
	if (!AttackState.bWhileMoving) GetCharacterMovement()->StopMovementImmediately();
	SetAttackState(EPDZombieAttackPhase::Windup, Direction);
	if (!AttackState.bWhileMoving)
	{
		// 던지기 동작이 시작되기 전(준비 초반)에 회전 동작으로 표적 쪽으로 돌아선다. 각도가 작거나 동작이 없으면 Tick이 일정 속도로 돌린다.
		const FPDZombieAttackAnim* ThrowAnim = GetCurrentAttackAnim();
		const float Lead = GetStats().ThrowWindupSeconds - (ThrowAnim ? ThrowAnim->StrikeSeconds : 0.0f);
		StartTurn(Direction, FMath::Max(GetStats().ThrowTurnMinSeconds, Lead));
	}
	GetWorldTimerManager().SetTimer(AttackTimer, this, &ThisClass::FinishWindup, GetStats().ThrowWindupSeconds, false);
	return true;
}

bool APDZombie::ShouldThrowWhileMoving() const
{
	const UPDZombieStatsData& Values = GetStats();
	const UCharacterMovementComponent* Movement = GetCharacterMovement();
	return Values.bCanThrow && Values.bThrowWhileMoving && Movement && Movement->IsMovingOnGround() &&
		GetVelocity().SizeSquared2D() >= FMath::Square(FMath::Max(1.0f, Values.ThrowWhileMovingMinSpeed));
}

float APDZombie::ComputeWalkingThrowYaw(const float MoveYaw, const float TargetYaw, const float MaxStrafeDegrees)
{
	const float Delta = FMath::FindDeltaAngleDegrees(MoveYaw, TargetYaw);
	return FRotator::NormalizeAxis(MoveYaw + FMath::Clamp(Delta, -MaxStrafeDegrees, MaxStrafeDegrees));
}

bool APDZombie::ComputeThrowVelocity(const FVector& Start, const FVector& End, const float Speed, const float GravityZ, FVector& OutVelocity)
{
	const float Gravity = FMath::Abs(GravityZ);
	if (Speed <= 0.0f || Gravity <= UE_KINDA_SMALL_NUMBER) return false;
	const FVector Delta = End - Start;
	const float Flat = Delta.Size2D();
	if (Flat < 1.0f)
	{
		OutVelocity = FVector(0.0, 0.0, Delta.Z >= 0.0 ? Speed : -Speed);
		return true;
	}
	// 정해진 속도로 그 지점을 지나는 두 포물선 중 낮은 쪽(빨리 닿는 쪽)의 각도.
	const double SpeedSquared = FMath::Square(static_cast<double>(Speed));
	const double Discriminant = SpeedSquared * SpeedSquared - Gravity * (Gravity * Flat * Flat + 2.0 * Delta.Z * SpeedSquared);
	if (Discriminant < 0.0) return false;
	const double Angle = FMath::Atan((SpeedSquared - FMath::Sqrt(Discriminant)) / (Gravity * Flat));
	OutVelocity = Delta.GetSafeNormal2D() * (Speed * FMath::Cos(Angle)) + FVector(0.0, 0.0, Speed * FMath::Sin(Angle));
	return true;
}

void APDZombie::ThrowProjectile()
{
	const AActor* Target = AttackTarget.Get();
	if (!HasAuthority() || !IsValid(Target)) return;
	const FVector TargetLocation = Target->GetActorLocation();
	const FPDZombieAttackAnim* Anim = GetCurrentAttackAnim();
	const bool bRightHand = AttackState.bMirrored;
	const TOptional<FVector> Hand = FindThrowPalmLocation(GetMesh(), Anim, bRightHand);
	const FVector Origin = Hand.Get(GetThrowOrigin());
	FCollisionQueryParams ReleaseTrace(SCENE_QUERY_STAT(PDZombieThrowRelease), false, this);
	ReleaseTrace.AddIgnoredActor(Target);
	if (GetWorld()->LineTraceTestByChannel(GetActorLocation(), Origin, ECC_Visibility, ReleaseTrace)) return;
	FVector Velocity;
	if (!ComputeThrowVelocity(Origin, TargetLocation, GetStats().ThrowSpeed, GetWorld()->GetGravityZ(), Velocity)) return;
	FActorSpawnParameters Params;
	Params.Owner = this;
	Params.Instigator = this;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	UClass* Class = ProjectileClass ? ProjectileClass.Get() : APDZombieProjectile::StaticClass();
	if (APDZombieProjectile* Projectile = GetWorld()->SpawnActor<APDZombieProjectile>(Class, Origin, Velocity.Rotation(), Params))
	{
		Projectile->Launch(*this, Velocity, GetStats().ThrowDamage, GetStats().ThrowPenetration);
		UE_LOG(LogPDZombieAttack, Verbose, TEXT("%s throws %s at %s (%.0f cm) from %s %s (montage %s)"),
			*GetName(), *Projectile->GetName(), *GetNameSafe(Target), FVector::Dist(Origin, TargetLocation),
			!Hand.IsSet() ? TEXT("fallback") : (bRightHand ? TEXT("right palm") : TEXT("left palm")),
			*Origin.ToCompactString(), Anim ? *GetNameSafe(Anim->Montage) : TEXT("None"));
	}
}

void APDZombie::FinishRecovery()
{
	GetWorldTimerManager().ClearTimer(AttackTimer);
	SetAttackState(EPDZombieAttackPhase::None, AttackState.LockedDirection);
}

int32 APDZombie::ApplyStrike()
{
	UPDAbilitySystemComponent* SourceASC = GetPDAbilitySystemComponent();
	if (!SourceASC) return 0;
	const float MinDot = FMath::Cos(FMath::DegreesToRadians(GetStats().AttackAngleDegrees * 0.5f));
	int32 Hits = 0;
	TSet<APDCharacterBase*> Candidates;
	for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
	{
		if (APDCharacterBase* Player = It->IsValid() ? Cast<APDCharacterBase>(It->Get()->GetPawn()) : nullptr)
			Candidates.Add(Player);
	}
	const float Radius = GetStats().AttackReach + GetCapsuleComponent()->GetScaledCapsuleRadius();
	TArray<FOverlapResult> Overlaps;
	GetWorld()->OverlapMultiByObjectType(Overlaps, GetActorLocation(), FQuat::Identity,
		FCollisionObjectQueryParams(ECC_Pawn),
		FCollisionShape::MakeCapsule(Radius, FMath::Max(Radius, GetStats().MaxAttackHeightDifference)));
	for (const FOverlapResult& Overlap : Overlaps)
	{
		APDCharacterBase* Body = Cast<APDCharacterBase>(Overlap.GetActor());
		if (UPDRaiderStatsComponent::IsRaider(Body)) Candidates.Add(Body);
	}
	for (APDCharacterBase* Candidate : Candidates)
	{
		if (!Candidate || Candidate == this || Candidate->IsDead()) continue;
		if (GetSurfaceDistance2D(Candidate) > GetStats().AttackReach) continue;
		if (FMath::Abs(Candidate->GetActorLocation().Z - GetActorLocation().Z) > GetStats().MaxAttackHeightDifference) continue;
		const FVector ToCandidate = (Candidate->GetActorLocation() - GetActorLocation()).GetSafeNormal2D();
		if (!ToCandidate.IsNearlyZero() && FVector::DotProduct(AttackState.LockedDirection, ToCandidate) < MinDot) continue;
		if (!HasClearLine(Candidate)) continue;
		if (UPDAbilitySystemComponent* TargetASC = Candidate->GetPDAbilitySystemComponent())
		{
			if (UPDGE_Damage::ApplyDamage(*SourceASC, *TargetASC, GetStats().AttackDamage, this, GetStats().AttackPenetration)) ++Hits;
		}
	}
	return Hits;
}

void APDZombie::CancelAttack()
{
	GetWorldTimerManager().ClearTimer(AttackTimer);
	if (HasAuthority() && IsAttacking())
	{
		SetAttackState(EPDZombieAttackPhase::None, AttackState.LockedDirection);
	}
}

void APDZombie::HandleLifeStateChanged(EPDLifeState PreviousState, EPDLifeState NewState)
{
	if (NewState == EPDLifeState::Alive) return;
	CancelAttack();
	CancelTurn();
	if (NewState != EPDLifeState::Dead) return;
	// BeginPlay에서 이미 죽은 상태로 들어온 경우(늦은 접속 등)는 사망 소리를 내지 않는다.
	if (PreviousState != EPDLifeState::Dead) PlayDeathVoice();
	if (HasAuthority() && !bDeathProcessed)
	{
		bDeathProcessed = true;
		OnZombieDied.Broadcast(this);
		BP_OnDied();
		// 좀비 시체는 열 수 없고 잠시 뒤 사라진다(서버가 없애면 모든 기기에서 사라짐).
		if (GetStats().CorpseLifeSeconds > 0.0f) SetLifeSpan(GetStats().CorpseLifeSeconds);
	}
	SetActorTickEnabled(false);
	// 래그돌 중에는 체력 컴포넌트가 정한 애니메이션 갱신 방식을 그대로 둔다. 시체는 목소리를 다시 내지 않는다.
	GetWorldTimerManager().ClearTimer(OffscreenAnimationTimer);
	GetWorldTimerManager().ClearTimer(VoiceRetryTimer);
}

void APDZombie::UpdateOffscreenAnimation()
{
	// 이 기기의 듣는 위치(카메라)에서 가까운지 본다. 카메라가 없으면 내 캐릭터 위치.
	if (const APlayerCameraManager* Camera = UGameplayStatics::GetPlayerCameraManager(this, 0)) ApplyOffscreenAnimation(Camera->GetCameraLocation());
	else if (const APawn* Local = UGameplayStatics::GetPlayerPawn(this, 0)) ApplyOffscreenAnimation(Local->GetActorLocation());
}

void APDZombie::ApplyOffscreenAnimation(const FVector& Listener)
{
	USkeletalMeshComponent* Body = GetMesh();
	if (!Body || !IsAlive()) return;
	const float Distance = UPDZombieBalanceData::Get().OffscreenAnimationDistance;
	Body->VisibilityBasedAnimTickOption = FVector::DistSquared(Listener, GetActorLocation()) <= FMath::Square(Distance)
		? EVisibilityBasedAnimTickOption::AlwaysTickPose : EVisibilityBasedAnimTickOption::OnlyTickMontagesWhenNotRendered;
}

void APDZombie::SetAttackState(const EPDZombieAttackPhase Phase, const FVector& LockedDirection)
{
	const FPDZombieAttackState Previous = AttackState;
	if (UCharacterMovementComponent* Movement = GetCharacterMovement())
	{
		// 공격하는 동안만 감속을 바꾸고 몸 방향을 Tick이 정하게 한다. 끝나면 원래 이동 설정으로 되돌린다.
		if (Previous.Phase == EPDZombieAttackPhase::None && Phase != EPDZombieAttackPhase::None)
		{
			MoveBrakingDeceleration = Movement->BrakingDecelerationWalking;
			Movement->BrakingDecelerationWalking = GetStats().AttackBrakingDeceleration;
			bMoveOrientsToMovement = Movement->bOrientRotationToMovement;
			Movement->bOrientRotationToMovement = false;
		}
		else if (Previous.Phase != EPDZombieAttackPhase::None && Phase == EPDZombieAttackPhase::None)
		{
			Movement->BrakingDecelerationWalking = MoveBrakingDeceleration;
			Movement->bOrientRotationToMovement = bMoveOrientsToMovement;
			AttackTarget.Reset();
		}
	}
	AttackState.Phase = Phase;
	if ((Previous.Phase == EPDZombieAttackPhase::None) != (Phase == EPDZombieAttackPhase::None))
	{
		ApplyWalkSpeed();
		SetActorTickEnabled((Phase != EPDZombieAttackPhase::None || IsTurning()) && IsAlive());
	}
	AttackState.PhaseStartServerTime = GetServerTime();
	AttackState.LockedDirection = LockedDirection;
	PresentAttackState(Previous);
	ForceNetUpdate();
}

float APDZombie::GetServerTime() const
{
	const UWorld* World = GetWorld();
	const AGameStateBase* GameState = World ? World->GetGameState() : nullptr;
	return GameState ? GameState->GetServerWorldTimeSeconds() : (World ? World->GetTimeSeconds() : 0.0f);
}

void APDZombie::OnRep_AttackState(const FPDZombieAttackState& PreviousState)
{
	PresentAttackState(PreviousState);
}

void APDZombie::PresentAttackState(const FPDZombieAttackState& PreviousState)
{
	UE_LOG(LogPDZombieAttack, Verbose, TEXT("%s attack %s -> %s (%s)"), *GetName(),
		*UEnum::GetValueAsString(PreviousState.Phase), *UEnum::GetValueAsString(AttackState.Phase),
		HasAuthority() ? TEXT("server") : TEXT("client"));
	const FPDZombieAttackAnim* Anim = GetCurrentAttackAnim();
	const bool bNewWindup = AttackState.Phase == EPDZombieAttackPhase::Windup &&
		(PreviousState.Phase != EPDZombieAttackPhase::Windup || PreviousState.PhaseStartServerTime != AttackState.PhaseStartServerTime);
	const bool bMissedWindup = AttackState.Phase == EPDZombieAttackPhase::Recovery && PreviousState.Phase == EPDZombieAttackPhase::None;
	if (bNewWindup || bMissedWindup)
	{
		// 새 공격이면 동작 유무와 관계없이 이전 공격의 풀기·시작 예약을 지운다(동작이 빈 공격 중에 이전 예약이 남아 실행되지 않게).
		GetWorldTimerManager().ClearTimer(AttackMontageEndTimer);
		GetWorldTimerManager().ClearTimer(AttackMontageStartTimer);
	}
	if (Anim && IsValid(Anim->Montage) && (GetNetMode() != NM_DedicatedServer || AttackState.bThrow))
	{
		if (bNewWindup || bMissedWindup)
		{
			const float PhaseElapsed = FMath::Max(0.0f, GetServerTime() - AttackState.PhaseStartServerTime);
			const float Elapsed = PhaseElapsed + (bMissedWindup ? GetCurrentWindupSeconds() : 0.0f);
			float StartSeconds = 0.0f;
			float PlayRate = 1.0f;
			float Delay = 0.0f;
			if (AttackState.bThrow && Anim->StrikeSeconds > 0.0f)
			{
				// 던지기는 준비 시간에 맞춰 느리게 늘이지 않는다(돌을 놓은 뒤 휘두름까지 슬로 모션이 된다).
				// 준비 초반은 동작 없이 표적 쪽으로 돌아서고, 손을 놓는 순간이 준비 끝에 오도록 늦게 시작해 원래 속도로 재생한다.
				ComputeThrowMontageStart(GetCurrentWindupSeconds(), Anim->StrikeSeconds, Elapsed, Delay, StartSeconds);
			}
			else
			{
				GetAttackMontageTiming(*Anim, StartSeconds, PlayRate);
				StartSeconds += Elapsed * PlayRate;
			}
			if (Delay > 0.0f)
			{
				GetWorldTimerManager().SetTimer(AttackMontageStartTimer,
					FTimerDelegate::CreateUObject(this, &ThisClass::PlayAttackMontage, StartSeconds, PlayRate), Delay, false);
			}
			else
			{
				PlayAttackMontage(StartSeconds, PlayRate);
			}
		}
		else if (AttackState.Phase == EPDZombieAttackPhase::None && PreviousState.Phase == EPDZombieAttackPhase::Windup &&
			GetServerTime() - PreviousState.PhaseStartServerTime < GetCurrentWindupSeconds())
		{
			// 타격 전에 끊긴 공격은 동작도 멈춘다(아직 시작하지 않은 던지기 동작은 예약을 지운다).
			// 준비 시간을 다 채웠으면 타격한 뒤 후딜까지 끝난 것을 한 번에 받은 것이다(복제가 밀림). 휘두르던 동작은 그대로 둔다.
			GetWorldTimerManager().ClearTimer(AttackMontageEndTimer);
			GetWorldTimerManager().ClearTimer(AttackMontageStartTimer);
			StopAnimMontage(Anim->Montage);
		}
	}
	BP_AttackStateChanged(AttackState);
}

void APDZombie::ComputeThrowMontageStart(const float WindupSeconds, const float StrikeSeconds, const float ElapsedSeconds,
	float& OutDelay, float& OutStartSeconds)
{
	// 준비를 시작한 뒤 (준비 시간 - 손 놓는 시각)이 지났을 때 동작의 처음이 온다. 준비가 더 짧으면 앞부분을 건너뛴다.
	const float Position = ElapsedSeconds - (WindupSeconds - StrikeSeconds);
	OutDelay = FMath::Max(0.0f, -Position);
	OutStartSeconds = FMath::Max(0.0f, Position);
}

void APDZombie::PlayAttackMontage(const float StartSeconds, const float PlayRate)
{
	const FPDZombieAttackAnim* Anim = GetCurrentAttackAnim();
	UAnimInstance* AnimInstance = GetMesh() ? GetMesh()->GetAnimInstance() : nullptr;
	if (!IsAttacking() || !Anim || !IsValid(Anim->Montage) || !AnimInstance) return;
	const float MontageEnd = Anim->EndSeconds > 0.0f ? Anim->EndSeconds : Anim->Montage->GetPlayLength();
	if (StartSeconds < MontageEnd && PlayRate > 0.0f &&
		AnimInstance->Montage_Play(Anim->Montage, PlayRate, EMontagePlayReturnType::MontageLength, StartSeconds) > 0.0f &&
		Anim->EndSeconds > 0.0f)
	{
		GetWorldTimerManager().SetTimer(AttackMontageEndTimer, this, &ThisClass::EndAttackMontage,
			(Anim->EndSeconds - StartSeconds) / PlayRate, false);
	}
}

#if !UE_BUILD_SHIPPING
namespace PDZombieDebug
{
	/** 호스트 몸에서 가장 가까운 살아 있는 좀비에게 피해를 준다(개발용). 조준 없이 피격 반응·사망 방향을 시험한다. */
	void HitNearest(const TArray<FString>& Args, UWorld* World)
	{
		const float Damage = Args.IsValidIndex(0) ? FMath::Max(1.0f, FCString::Atof(*Args[0])) : 10.0f;
		const APlayerController* Controller = World ? World->GetFirstPlayerController() : nullptr;
		APDCharacterBase* Body = Controller ? Cast<APDCharacterBase>(Controller->GetPawn()) : nullptr;
		if (!Body || World->GetNetMode() == NM_Client)
		{
			UE_LOG(LogPDZombieAttack, Warning, TEXT("PD.Zombie.Hit: needs the host's own body in a game world."));
			return;
		}
		APDZombie* Nearest = nullptr;
		double Best = TNumericLimits<double>::Max();
		for (TActorIterator<APDZombie> It(World); It; ++It)
		{
			const double Distance = FVector::DistSquared(It->GetActorLocation(), Body->GetActorLocation());
			if (It->IsAlive() && Distance < Best)
			{
				Best = Distance;
				Nearest = *It;
			}
		}
		UPDAbilitySystemComponent* Source = Body->GetPDAbilitySystemComponent();
		UPDAbilitySystemComponent* Target = Nearest ? Nearest->GetPDAbilitySystemComponent() : nullptr;
		const bool bApplied = Source && Target && UPDGE_Damage::ApplyDamage(*Source, *Target, Damage, Body);
		UE_LOG(LogPDZombieAttack, Display, TEXT("PD.Zombie.Hit %.0f -> %s (%s)"), Damage, *GetNameSafe(Nearest),
			bApplied ? TEXT("applied") : TEXT("failed"));
	}

	FAutoConsoleCommandWithWorldAndArgs HitCommand(
		TEXT("PD.Zombie.Hit"),
		TEXT("호스트에게 가장 가까운 좀비에게 피해를 준다(개발용): PD.Zombie.Hit [Damage=10]"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&HitNearest));
}
#endif
