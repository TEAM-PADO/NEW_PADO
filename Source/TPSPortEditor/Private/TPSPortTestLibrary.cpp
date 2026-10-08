#include "TPSPortTestLibrary.h"

#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Components/SkeletalMeshComponent.h"
#include "Containers/Ticker.h"
#include "Dom/JsonObject.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Controller.h"
#include "HAL/PlatformTime.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "TimerManager.h"
#include "TPSAnimationProfile.h"
#include "TPSCharacterBase.h"
#include "TPSCharacterMovementComponent.h"
#include "PADO/Inventory/PDInventoryCommandComponent.h"
#include "PADO/Item/Component/PDHeldItemComponent.h"
#include "PADO/Item/Definition/PDItemDefinition.h"

namespace TPSPortTests
{
	TMap<TWeakObjectPtr<ATPSCharacterBase>, uint64> ActiveDrives;
	uint64 NextDriveId = 0;

	const TCHAR* NetModeName(ENetMode Mode)
	{
		switch (Mode)
		{
		case NM_Client: return TEXT("Client");
		case NM_ListenServer: return TEXT("ListenServer");
		case NM_DedicatedServer: return TEXT("DedicatedServer");
		default: return TEXT("Standalone");
		}
	}

	const TCHAR* RoleName(ENetRole Role)
	{
		switch (Role)
		{
		case ROLE_Authority: return TEXT("Authority");
		case ROLE_AutonomousProxy: return TEXT("AutonomousProxy");
		case ROLE_SimulatedProxy: return TEXT("SimulatedProxy");
		default: return TEXT("None");
		}
	}

	TSharedRef<FJsonObject> Vector(const FVector& Value)
	{
		TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
		Result->SetNumberField(TEXT("x"), Value.X);
		Result->SetNumberField(TEXT("y"), Value.Y);
		Result->SetNumberField(TEXT("z"), Value.Z);
		return Result;
	}

	TSharedRef<FJsonObject> Rotation(const FRotator& Value)
	{
		TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
		Result->SetNumberField(TEXT("pitch"), Value.Pitch);
		Result->SetNumberField(TEXT("yaw"), Value.Yaw);
		Result->SetNumberField(TEXT("roll"), Value.Roll);
		return Result;
	}

	TArray<ATPSCharacterBase*> Pawns(UWorld* World)
	{
		TArray<ATPSCharacterBase*> Result;
		for (TActorIterator<ATPSCharacterBase> It(World); It; ++It)
		{
			if (IsValid(*It)) Result.Add(*It);
		}
		Result.Sort([](const ATPSCharacterBase& A, const ATPSCharacterBase& B)
		{
			return A.GetName() < B.GetName();
		});
		return Result;
	}

	ATPSCharacterBase* ServerPawn(int32 PlayerIndex)
	{
		if (!GEngine || PlayerIndex < 0) return nullptr;
		UWorld* ServerWorld = nullptr;
		int32 LowestPIEInstance = MAX_int32;
		for (const FWorldContext& Context : GEngine->GetWorldContexts())
		{
			UWorld* World = Context.World();
			if (Context.WorldType == EWorldType::PIE && World
				&& (World->GetNetMode() == NM_DedicatedServer || World->GetNetMode() == NM_ListenServer)
				&& Context.PIEInstance < LowestPIEInstance)
			{
				LowestPIEInstance = Context.PIEInstance;
				ServerWorld = World;
			}
		}
		if (!ServerWorld) return nullptr;
		const TArray<ATPSCharacterBase*> Candidates = Pawns(ServerWorld);
		return Candidates.IsValidIndex(PlayerIndex) && Candidates[PlayerIndex]->HasAuthority()
			? Candidates[PlayerIndex] : nullptr;
	}

	TSharedRef<FJsonObject> Snapshot(const FTPSAnimationState& State)
	{
		TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
		Result->SetObjectField(TEXT("actor_location"), Vector(State.ActorTransform.GetLocation()));
		Result->SetObjectField(TEXT("actor_rotation"), Rotation(State.ActorTransform.Rotator()));
		Result->SetObjectField(TEXT("velocity"), Vector(State.Velocity));
		Result->SetObjectField(TEXT("acceleration"), Vector(State.Acceleration));
		Result->SetObjectField(TEXT("local_velocity"), Vector(State.LocalVelocity));
		Result->SetNumberField(TEXT("speed"), State.Speed);
		Result->SetNumberField(TEXT("max_speed"), State.MaxSpeed);
		Result->SetNumberField(TEXT("max_acceleration"), State.MaxAcceleration);
		Result->SetNumberField(TEXT("max_deceleration"), State.MaxDeceleration);
		Result->SetNumberField(TEXT("movement_mode"), static_cast<uint8>(State.MovementMode.GetValue()));
		Result->SetNumberField(TEXT("gait"), static_cast<uint8>(State.Gait));
		Result->SetBoolField(TEXT("wants_walk"), State.bWantsToWalk);
		Result->SetBoolField(TEXT("wants_sprint"), State.bWantsToSprint);
		Result->SetBoolField(TEXT("wants_aim"), State.bWantsToAim);
		Result->SetBoolField(TEXT("wants_crouch"), State.bWantsToCrouch);
		Result->SetBoolField(TEXT("aiming"), State.bAiming);
		Result->SetBoolField(TEXT("crouched"), State.bCrouched);
		Result->SetBoolField(TEXT("falling"), State.bFalling);
		Result->SetBoolField(TEXT("just_landed"), State.bJustLanded);
		Result->SetObjectField(TEXT("land_velocity"), Vector(State.LandVelocity));
		Result->SetBoolField(TEXT("has_ground"), State.bHasGround);
		Result->SetObjectField(TEXT("ground_location"), Vector(State.GroundLocation));
		Result->SetObjectField(TEXT("ground_normal"), Vector(State.GroundNormal));
		Result->SetObjectField(TEXT("orientation_intent"), Rotation(State.OrientationIntent));
		Result->SetObjectField(TEXT("aim_rotation"), Rotation(State.AimRotation));
		Result->SetNumberField(TEXT("aim_yaw"), State.AimYaw);
		Result->SetNumberField(TEXT("aim_pitch"), State.AimPitch);
		return Result;
	}
}

FString UTPSPortTestLibrary::CapturePIEState()
{
	check(IsInGameThread());
	TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
	TArray<TSharedPtr<FJsonValue>> Worlds;
	if (GEngine)
	{
		for (const FWorldContext& Context : GEngine->GetWorldContexts())
		{
			UWorld* World = Context.World();
			if (Context.WorldType != EWorldType::PIE || !World) continue;
			TSharedRef<FJsonObject> WorldInfo = MakeShared<FJsonObject>();
			WorldInfo->SetStringField(TEXT("world_name"), World->GetName());
			WorldInfo->SetNumberField(TEXT("pie_instance"), Context.PIEInstance);
			WorldInfo->SetStringField(TEXT("net_mode"), TPSPortTests::NetModeName(World->GetNetMode()));
			WorldInfo->SetNumberField(TEXT("time_seconds"), World->GetTimeSeconds());
			TArray<TSharedPtr<FJsonValue>> Characters;
			for (ATPSCharacterBase* Pawn : TPSPortTests::Pawns(World))
			{
				TSharedRef<FJsonObject> Info = MakeShared<FJsonObject>();
				Info->SetStringField(TEXT("name"), Pawn->GetName());
				Info->SetStringField(TEXT("path"), Pawn->GetPathName());
				Info->SetStringField(TEXT("local_role"), TPSPortTests::RoleName(Pawn->GetLocalRole()));
				Info->SetBoolField(TEXT("locally_controlled"), Pawn->IsLocallyControlled());
				Info->SetObjectField(TEXT("location"), TPSPortTests::Vector(Pawn->GetActorLocation()));
				Info->SetObjectField(TEXT("rotation"), TPSPortTests::Rotation(Pawn->GetActorRotation()));
				Info->SetObjectField(TEXT("velocity"), TPSPortTests::Vector(Pawn->GetVelocity()));
				Info->SetNumberField(TEXT("speed"), Pawn->GetVelocity().Size2D());
				Info->SetObjectField(TEXT("view_rotation"), TPSPortTests::Rotation(Pawn->GetAimViewRotation()));
				Info->SetObjectField(TEXT("native_state"), TPSPortTests::Snapshot(Pawn->GetAnimationState()));
				Info->SetStringField(TEXT("profile"), GetPathNameSafe(Pawn->GetAnimationProfile()));
				const UTPSCharacterMovementComponent* Movement = Pawn->GetTPSMovement();
				Info->SetBoolField(TEXT("aiming"), Movement->IsAiming());
				Info->SetBoolField(TEXT("sprinting"), Movement->IsSprinting());
				Info->SetBoolField(TEXT("wants_walk"), Movement->IsWalkingRequested());
				Info->SetBoolField(TEXT("wants_sprint"), Movement->IsSprintingRequested());
				Info->SetBoolField(TEXT("wants_aim"), Movement->IsAimingRequested());
				Info->SetBoolField(TEXT("wants_crouch"), static_cast<bool>(Movement->bWantsToCrouch));
				const FTPSAnimationActionState Action = Pawn->GetAnimationActionState();
				TSharedRef<FJsonObject> ActionInfo = MakeShared<FJsonObject>();
				ActionInfo->SetNumberField(TEXT("revision"), Action.Revision);
				ActionInfo->SetStringField(TEXT("action"), Action.Action.ToString());
				ActionInfo->SetStringField(TEXT("montage"), GetPathNameSafe(Action.Montage.Get()));
				ActionInfo->SetNumberField(TEXT("play_rate"), Action.PlayRate);
				ActionInfo->SetNumberField(TEXT("server_start_time"), Action.ServerStartTime);
				ActionInfo->SetBoolField(TEXT("active"), Action.bActive);
				ActionInfo->SetBoolField(TEXT("full_body"), Action.bFullBody);
				Info->SetObjectField(TEXT("animation_action"), ActionInfo);
				UAnimInstance* Anim = Pawn->GetMesh() ? Pawn->GetMesh()->GetAnimInstance() : nullptr;
				Info->SetStringField(TEXT("anim_class"), Anim ? Anim->GetClass()->GetPathName() : TEXT("None"));
				Info->SetBoolField(TEXT("any_montage_playing"), Anim && Anim->IsAnyMontagePlaying());
				Info->SetStringField(TEXT("current_montage"), GetPathNameSafe(Anim ? Anim->GetCurrentActiveMontage() : nullptr));
				Info->SetBoolField(TEXT("action_montage_playing"), Anim && Action.Montage && Anim->Montage_IsPlaying(Action.Montage));
				Info->SetNumberField(TEXT("montage_instance_count"), Anim ? Anim->MontageInstances.Num() : 0);
				Characters.Add(MakeShared<FJsonValueObject>(Info));
			}
			WorldInfo->SetArrayField(TEXT("pawns"), Characters);
			Worlds.Add(MakeShared<FJsonValueObject>(WorldInfo));
		}
	}
	Result->SetNumberField(TEXT("pie_world_count"), Worlds.Num());
	Result->SetArrayField(TEXT("worlds"), Worlds);
	FString Output;
	FJsonSerializer::Serialize(Result, TJsonWriterFactory<>::Create(&Output));
	return Output;
}

bool UTPSPortTestLibrary::DriveClient(int32 PIEInstance, float Seconds, FVector2D MoveInput,
	bool bAim, bool bSprint, FRotator ViewRotation)
{
	check(IsInGameThread());
	if (!GEngine || !FMath::IsFinite(Seconds) || Seconds <= 0.f || MoveInput.ContainsNaN() || ViewRotation.ContainsNaN()) return false;
	const FWorldContext* Context = GEngine->GetWorldContextFromPIEInstance(PIEInstance);
	UWorld* World = Context ? Context->World() : nullptr;
	if (!World || Context->WorldType != EWorldType::PIE || World->GetNetMode() != NM_Client) return false;
	for (ATPSCharacterBase* Pawn : TPSPortTests::Pawns(World))
	{
		if (!Pawn->IsLocallyControlled() || Pawn->HasAuthority() || !Pawn->GetController()) continue;
		const TWeakObjectPtr<ATPSCharacterBase> WeakPawn(Pawn);
		const TWeakObjectPtr<UWorld> WeakWorld(World);
		const uint64 DriveId = ++TPSPortTests::NextDriveId;
		TPSPortTests::ActiveDrives.Add(WeakPawn, DriveId);
		const double EndTime = FPlatformTime::Seconds() + Seconds;
		const FVector2D ClampedInput = MoveInput.GetClampedToMaxSize(1.0);
		Pawn->SetAimIntent(bAim);
		Pawn->SetSprintIntent(bSprint);
		Pawn->GetController()->SetControlRotation(ViewRotation.GetNormalized());
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda(
			[WeakPawn, WeakWorld, DriveId, EndTime, ClampedInput](float)
			{
				const uint64* CurrentDrive = TPSPortTests::ActiveDrives.Find(WeakPawn);
				if (!CurrentDrive || *CurrentDrive != DriveId) return false;
				ATPSCharacterBase* DrivenPawn = WeakPawn.Get();
				UWorld* DrivenWorld = WeakWorld.Get();
				if (!DrivenPawn || !DrivenWorld || DrivenPawn->GetWorld() != DrivenWorld
					|| DrivenWorld->WorldType != EWorldType::PIE || DrivenWorld->GetNetMode() != NM_Client
					|| DrivenPawn->HasAuthority() || !DrivenPawn->IsLocallyControlled())
				{
					TPSPortTests::ActiveDrives.Remove(WeakPawn);
					return false;
				}
				if (FPlatformTime::Seconds() >= EndTime)
				{
					DrivenPawn->SetAimIntent(false);
					DrivenPawn->SetSprintIntent(false);
					DrivenPawn->ConsumeMovementInputVector();
					TPSPortTests::ActiveDrives.Remove(WeakPawn);
					return false;
				}
				DrivenPawn->Move(ClampedInput);
				return true;
			}));
		return true;
	}
	return false;
}

int32 UTPSPortTestLibrary::PlayServerAction(FName Action, int32 PlayerIndex)
{
	check(IsInGameThread());
	ATPSCharacterBase* Pawn = TPSPortTests::ServerPawn(PlayerIndex);
	return Pawn ? Pawn->PlayAnimationAction(Action) : 0;
}

bool UTPSPortTestLibrary::CancelServerAction(int32 Revision, int32 PlayerIndex)
{
	check(IsInGameThread());
	ATPSCharacterBase* Pawn = TPSPortTests::ServerPawn(PlayerIndex);
	return Pawn && Pawn->CancelAnimationAction(Revision);
}

bool UTPSPortTestLibrary::QueueServerPulse(FName Action, int32 PlayerIndex)
{
	check(IsInGameThread());
	ATPSCharacterBase* Pawn = TPSPortTests::ServerPawn(PlayerIndex);
	if (!Pawn) return false;
	const TWeakObjectPtr<ATPSCharacterBase> WeakPawn(Pawn);
	Pawn->GetWorldTimerManager().SetTimerForNextTick(FTimerDelegate::CreateWeakLambda(Pawn,
		[WeakPawn, Action]
		{
			if (ATPSCharacterBase* AuthorityPawn = WeakPawn.Get())
			{
				if (!AuthorityPawn->PlayAnimationPulse(Action))
				{
					UE_LOG(LogTemp, Warning, TEXT("TPS PIE test: queued pulse '%s' was rejected by '%s'."),
						*Action.ToString(), *AuthorityPawn->GetPathName());
				}
			}
		}));
	return true;
}

bool UTPSPortTestLibrary::QueueWorldCall(UObject* Target, FName FunctionName, float DelaySeconds)
{
	check(IsInGameThread());
	UWorld* World = Target ? Target->GetWorld() : nullptr;
	UFunction* Function = Target ? Target->FindFunction(FunctionName) : nullptr;
	if (!World || !Function)
	{
		return false;
	}
	for (TFieldIterator<FProperty> It(Function); It && It->HasAnyPropertyFlags(CPF_Parm); ++It)
	{
		// Object inputs are passed as null (e.g. Kill(Instigator, EffectCauser)); anything else cannot be queued.
		if (!It->HasAnyPropertyFlags(CPF_ReturnParm) && !CastField<FObjectPropertyBase>(*It))
		{
			UE_LOG(LogTemp, Warning, TEXT("TPS PIE test: %s takes non-object parameters and cannot be queued."), *FunctionName.ToString());
			return false;
		}
	}
	const TWeakObjectPtr<UObject> WeakTarget(Target);
	const FTimerDelegate Call = FTimerDelegate::CreateWeakLambda(Target, [WeakTarget, FunctionName]
	{
		UObject* Object = WeakTarget.Get();
		UFunction* Queued = Object ? Object->FindFunction(FunctionName) : nullptr;
		if (!Queued)
		{
			return;
		}
		// Zeroed parameters: object inputs are null, the return value is discarded.
		uint8* Params = static_cast<uint8*>(FMemory_Alloca(FMath::Max<int32>(Queued->ParmsSize, 1)));
		FMemory::Memzero(Params, FMath::Max<int32>(Queued->ParmsSize, 1));
		Queued->InitializeStruct(Params);
		Object->ProcessEvent(Queued, Params);
		Queued->DestroyStruct(Params);
	});
	if (DelaySeconds > 0.f)
	{
		FTimerHandle Handle;
		World->GetTimerManager().SetTimer(Handle, Call, DelaySeconds, false);
	}
	else
	{
		World->GetTimerManager().SetTimerForNextTick(Call);
	}
	return true;
}

bool UTPSPortTestLibrary::QueueInventoryCommand(
	UPDInventoryCommandComponent* Commands,
	const FPDInventoryCommand& Command,
	float DelaySeconds)
{
	check(IsInGameThread());
	UWorld* World = Commands ? Commands->GetWorld() : nullptr;
	if (!World)
	{
		return false;
	}

	const TWeakObjectPtr<UPDInventoryCommandComponent> WeakCommands(Commands);
	const FTimerDelegate Call = FTimerDelegate::CreateWeakLambda(Commands, [WeakCommands, Command]
	{
		if (UPDInventoryCommandComponent* Live = WeakCommands.Get())
		{
			Live->SubmitCommand(Command);
		}
	});
	if (DelaySeconds > 0.f)
	{
		FTimerHandle Handle;
		World->GetTimerManager().SetTimer(Handle, Call, DelaySeconds, false);
	}
	else
	{
		World->GetTimerManager().SetTimerForNextTick(Call);
	}
	return true;
}

bool UTPSPortTestLibrary::QueueReloadWithAmmo(
	ATPSCharacterBase* Character,
	UPDItemDefinition* AmmoDefinition,
	float DelaySeconds)
{
	check(IsInGameThread());
	UWorld* World = Character ? Character->GetWorld() : nullptr;
	if (!World || !Character->GetHeldItemComponent())
	{
		return false;
	}

	const FGameplayTag AmmoItemId = AmmoDefinition ? AmmoDefinition->ItemId : FGameplayTag();
	const TWeakObjectPtr<ATPSCharacterBase> WeakCharacter(Character);
	const FTimerDelegate Call = FTimerDelegate::CreateWeakLambda(Character, [WeakCharacter, AmmoItemId]
	{
		if (ATPSCharacterBase* Live = WeakCharacter.Get())
		{
			Live->GetHeldItemComponent()->TryReloadHeldItemWithAmmo(AmmoItemId);
		}
	});
	if (DelaySeconds > 0.f)
	{
		FTimerHandle Handle;
		World->GetTimerManager().SetTimer(Handle, Call, DelaySeconds, false);
	}
	else
	{
		World->GetTimerManager().SetTimerForNextTick(Call);
	}
	return true;
}

bool UTPSPortTestLibrary::QueueEquipmentSlotSelection(
	UPDInventoryCommandComponent* Commands,
	int32 EquipmentSlot,
	float DelaySeconds)
{
	check(IsInGameThread());
	UWorld* World = Commands ? Commands->GetWorld() : nullptr;
	if (!World)
	{
		return false;
	}

	const TWeakObjectPtr<UPDInventoryCommandComponent> WeakCommands(Commands);
	const FTimerDelegate Call = FTimerDelegate::CreateWeakLambda(Commands, [WeakCommands, EquipmentSlot]
	{
		if (UPDInventoryCommandComponent* Live = WeakCommands.Get())
		{
			Live->SelectEquipmentSlot(EquipmentSlot);
		}
	});
	if (DelaySeconds > 0.f)
	{
		FTimerHandle Handle;
		World->GetTimerManager().SetTimer(Handle, Call, DelaySeconds, false);
	}
	else
	{
		World->GetTimerManager().SetTimerForNextTick(Call);
	}
	return true;
}

bool UTPSPortTestLibrary::QueueQuickslotSelection(
	UPDInventoryCommandComponent* Commands,
	int32 Quickslot,
	float DelaySeconds)
{
	check(IsInGameThread());
	UWorld* World = Commands ? Commands->GetWorld() : nullptr;
	if (!World)
	{
		return false;
	}

	const TWeakObjectPtr<UPDInventoryCommandComponent> WeakCommands(Commands);
	const FTimerDelegate Call = FTimerDelegate::CreateWeakLambda(Commands, [WeakCommands, Quickslot]
	{
		if (UPDInventoryCommandComponent* Live = WeakCommands.Get())
		{
			Live->SelectQuickslot(Quickslot);
		}
	});
	if (DelaySeconds > 0.f)
	{
		FTimerHandle Handle;
		World->GetTimerManager().SetTimer(Handle, Call, DelaySeconds, false);
	}
	else
	{
		World->GetTimerManager().SetTimerForNextTick(Call);
	}
	return true;
}
