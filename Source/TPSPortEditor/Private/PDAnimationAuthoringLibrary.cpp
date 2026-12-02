#include "PDAnimationAuthoringLibrary.h"
#include "Chooser.h"
#include "ChooserPropertyAccess.h"
#include "EnumColumn.h"
#include "ObjectChooser_Asset.h"

#include "Animation/BlendProfile.h"
#include "Animation/Skeleton.h"
#include "Animation/MirrorDataTable.h"
#include "Animation/AnimSequence.h"
#include "Animation/AnimNotifies/AnimNotify.h"
#include "Animation/AnimNotifies/AnimNotifyState.h"
#include "Animation/AnimData/IAnimationDataModel.h"
#include "Animation/AnimData/CurveIdentifier.h"
#include "Components/SkeletalMeshComponent.h"
#include "Curves/RealCurve.h"
#include "Engine/Blueprint.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/SCS_Node.h"
#include "Engine/SimpleConstructionScript.h"
#include "GameFramework/Character.h"
#include "K2Node_VariableGet.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "PoseSearch/PoseSearchDatabase.h"
#include "PoseSearch/PoseSearchDerivedData.h"
#include "Serialization/ArchiveReplaceObjectRef.h"
#include "UObject/UObjectHash.h"

int32 UPDAnimationAuthoringLibrary::SynchronizeRifleBranchInDatabase(UPoseSearchDatabase* Database,
	const TArray<UAnimSequence*>& Sequences)
{
	const FString Root(TEXT("/Game/PADO/Player/Anims/MHC/RifleLocomotion/"));
	if (!Database || !Database->GetOutermost()->GetName().StartsWith(Root) || Sequences.IsEmpty()) return -1;
	TArray<UAnimSequenceBase*> Assets;
	for (UAnimSequence* Sequence : Sequences)
	{
		if (!Sequence || !Sequence->GetOutermost()->GetName().StartsWith(Root)) return -1;
		Assets.Add(Sequence);
	}
	Database->SynchronizeWithExternalDependencies(Assets);
	return Database->GetNumAnimationAssets();
}

bool UPDAnimationAuthoringLibrary::AssignNativeSkeleton(USkeletalMesh* Mesh, USkeleton* Skeleton)
{
	if (!Mesh || !Skeleton || !Mesh->GetOutermost()->GetName().StartsWith(TEXT("/Game/PADO/"))) return false;
	Mesh->Modify();
	Mesh->SetSkeleton(Skeleton);
	Mesh->PostEditChange();
	Mesh->MarkPackageDirty();
	return Mesh->GetSkeleton() == Skeleton;
}

int32 UPDAnimationAuthoringLibrary::CopyRetargetedBoneTracks(UAnimSequence* Source, UAnimSequence* Target)
{
	const FString Root(TEXT("/Game/PADO/Player/Anims/MHC/"));
	if (!Source || !Target || Source == Target || !Source->GetDataModel() || !Target->GetDataModel()
		|| !Source->GetOutermost()->GetName().StartsWith(Root + TEXT("_RebakeStage/"))
		|| !Target->GetOutermost()->GetName().StartsWith(Root)
		|| Target->GetOutermost()->GetName().StartsWith(Root + TEXT("_RebakeStage/"))
		|| Source->GetSkeleton() != Target->GetSkeleton()
		|| Source->GetDataModel()->GetNumberOfKeys() != Target->GetDataModel()->GetNumberOfKeys()
		|| Source->GetDataModel()->GetFrameRate() != Target->GetDataModel()->GetFrameRate()) return -1;
	TArray<FName> Names;
	Source->GetDataModel()->GetBoneTrackNames(Names);
	TMap<FName, TArray<FTransform>> Tracks;
	for (FName Name : Names)
	{
		TArray<FTransform>& Keys = Tracks.Add(Name);
		Source->GetDataModel()->GetBoneTrackTransforms(Name, Keys);
		if (Keys.Num() != Target->GetDataModel()->GetNumberOfKeys()) return -1;
	}
	if (Tracks.IsEmpty()) return -1;
	Target->Modify();
	IAnimationDataController& Controller = Target->GetController();
	Controller.OpenBracket(FText::FromString(TEXT("Apply calibrated MetaHuman bone tracks")), false);
	Controller.RemoveAllBoneTracks(false);
	bool bSuccess = true;
	// Compressed root extraction requires the root track to be first.
	Names.Sort([Target](FName A, FName B)
	{
		return Target->GetSkeleton()->GetReferenceSkeleton().FindBoneIndex(A)
			< Target->GetSkeleton()->GetReferenceSkeleton().FindBoneIndex(B);
	});
	for (FName Name : Names)
	{
		TArray<FVector3f> Positions, Scales;
		TArray<FQuat4f> Rotations;
		for (const FTransform& Key : Tracks.FindChecked(Name))
		{
			Positions.Add(FVector3f(Key.GetTranslation()));
			Rotations.Add(FQuat4f(Key.GetRotation()));
			Scales.Add(FVector3f(Key.GetScale3D()));
		}
		bSuccess &= Controller.AddBoneCurve(Name, false);
		bSuccess &= Controller.SetBoneTrackKeys(Name, Positions, Rotations, Scales, false);
	}
	Controller.CloseBracket(false);
	Target->UpdateRetargetSourceAssetData();
	Target->MarkPackageDirty();
	// These scratch assets have no persisted consumers. Allow batch GC to release them.
	Source->ClearFlags(RF_Standalone);
	Source->GetOutermost()->SetDirtyFlag(false);
	Source->GetOutermost()->ClearFlags(RF_Standalone);
	return bSuccess ? Tracks.Num() : -1;
}

int32 UPDAnimationAuthoringLibrary::RescaleNativeSpeedCurve(UAnimSequence* Source, UAnimSequence* Target, float DistanceScale)
{
	if (!Source || !Target || Source == Target || !Source->GetDataModel() || !Target->GetDataModel()
		|| !Target->GetOutermost()->GetName().StartsWith(TEXT("/Game/PADO/Player/Anims/MHC/"))
		|| !FMath::IsFinite(DistanceScale) || DistanceScale <= 0.f) return -1;
	const FAnimationCurveIdentifier Id(TEXT("MoveData_Speed"), ERawCurveTrackTypes::RCT_Float);
	const FFloatCurve* Curve = Source->GetDataModel()->FindFloatCurve(Id);
	if (!Curve) return 0;
	if (!Target->GetDataModel()->FindFloatCurve(Id)) return -1;
	TArray<FRichCurveKey> Keys = Curve->FloatCurve.GetCopyOfKeys();
	for (FRichCurveKey& Key : Keys)
	{
		// Keep the Bezier handle's time coordinate when scaling its value axis.
		auto WeightScale = [DistanceScale](float Tangent)
		{
			const double Squared = double(Tangent) * double(Tangent);
			return float(FMath::Sqrt((1.0 + Squared * double(DistanceScale) * double(DistanceScale)) / (1.0 + Squared)));
		};
		if (Key.TangentWeightMode == RCTWM_WeightedArrive || Key.TangentWeightMode == RCTWM_WeightedBoth)
			Key.ArriveTangentWeight *= WeightScale(Key.ArriveTangent);
		if (Key.TangentWeightMode == RCTWM_WeightedLeave || Key.TangentWeightMode == RCTWM_WeightedBoth)
			Key.LeaveTangentWeight *= WeightScale(Key.LeaveTangent);
		Key.Value *= DistanceScale;
		Key.ArriveTangent *= DistanceScale;
		Key.LeaveTangent *= DistanceScale;
	}
	Target->Modify();
	const bool bSet = Target->GetController().SetCurveKeys(Id, Keys, false);
	if (bSet) Target->MarkPackageDirty();
	return bSet ? 1 : -1;
}

bool UPDAnimationAuthoringLibrary::CopyRetimedAnimationMetadata(UAnimSequence* Source, UAnimSequence* Target,
	float SourceStartTime, float DistanceScale)
{
	if (!Source || !Target || Source == Target || !Source->GetDataModel() || !Target->GetDataModel()
		|| !Target->GetOutermost()->GetName().StartsWith(TEXT("/Game/PADO/Player/Anims/MHC/RifleLocomotion/"))
		|| !FMath::IsFinite(SourceStartTime) || !FMath::IsFinite(DistanceScale) || DistanceScale <= 0.f) return false;
	for (const FFloatCurve& Curve : Source->GetDataModel()->GetFloatCurves())
		if (!Target->GetDataModel()->FindFloatCurve(FAnimationCurveIdentifier(Curve.GetName(), ERawCurveTrackTypes::RCT_Float)))
			return false;
	Target->Modify();
	IAnimationDataController& Controller = Target->GetController();
	Controller.OpenBracket(FText::FromString(TEXT("Align rifle metadata with imported bone timing")), false);
	bool bSuccess = true;
	for (const FFloatCurve& Curve : Source->GetDataModel()->GetFloatCurves())
	{
		TArray<FRichCurveKey> Keys = Curve.FloatCurve.GetCopyOfKeys();
		const float Scale = Curve.GetName() == FName(TEXT("MoveData_Speed")) ? DistanceScale : 1.f;
		for (FRichCurveKey& Key : Keys)
		{
			Key.Time -= SourceStartTime;
			auto ScaleWeight = [Scale](float Tangent)
			{
				const double Squared = double(Tangent) * double(Tangent);
				return float(FMath::Sqrt((1.0 + Squared * double(Scale) * double(Scale)) / (1.0 + Squared)));
			};
			if (Key.TangentWeightMode == RCTWM_WeightedArrive || Key.TangentWeightMode == RCTWM_WeightedBoth)
				Key.ArriveTangentWeight *= ScaleWeight(Key.ArriveTangent);
			if (Key.TangentWeightMode == RCTWM_WeightedLeave || Key.TangentWeightMode == RCTWM_WeightedBoth)
				Key.LeaveTangentWeight *= ScaleWeight(Key.LeaveTangent);
			Key.Value *= Scale;
			Key.ArriveTangent *= Scale;
			Key.LeaveTangent *= Scale;
		}
		// Retain neighboring keys outside the trimmed range: they define interpolation at the clip boundaries.
		bSuccess &= Controller.SetCurveKeys(FAnimationCurveIdentifier(Curve.GetName(), ERawCurveTrackTypes::RCT_Float), Keys, false);
	}
	Controller.CloseBracket(false);
	const float Length = Target->GetPlayLength();
	// Frame-aligned times may differ by a few float ULPs after subtracting the import origin.
	constexpr float BoundaryTolerance = 0.00001f;
	Target->AuthoredSyncMarkers.Reset();
	for (FAnimSyncMarker Marker : Source->AuthoredSyncMarkers)
	{
		Marker.Time -= SourceStartTime;
		if (Marker.Time >= -BoundaryTolerance && Marker.Time <= Length + BoundaryTolerance)
		{
			Marker.Time = FMath::Clamp(Marker.Time, 0.f, Length);
			Target->AuthoredSyncMarkers.Add(Marker);
		}
	}
	Target->Notifies.Reset();
	for (const FAnimNotifyEvent& Original : Source->Notifies)
	{
		const float Begin = Original.GetTime() - SourceStartTime;
		const float End = Begin + Original.GetDuration();
		const bool bState = Original.NotifyStateClass != nullptr;
		if (bState ? (End <= BoundaryTolerance || Begin >= Length - BoundaryTolerance)
			: (Begin < -BoundaryTolerance || Begin > Length + BoundaryTolerance)) continue;
		FAnimNotifyEvent Event = Original;
		if (Original.Notify)
			Event.Notify = DuplicateObject<UAnimNotify>(Original.Notify, Target,
				MakeUniqueObjectName(Target, Original.Notify->GetClass(), Original.Notify->GetFName()));
		if (Original.NotifyStateClass)
			Event.NotifyStateClass = DuplicateObject<UAnimNotifyState>(Original.NotifyStateClass, Target,
				MakeUniqueObjectName(Target, Original.NotifyStateClass->GetClass(), Original.NotifyStateClass->GetFName()));
		const float NewBegin = FMath::Clamp(Begin, 0.f, Length);
		const float NewEnd = FMath::Clamp(End, 0.f, Length);
		Event.Link(Target, NewBegin);
		Event.EndLink.Link(Target, bState ? NewEnd : NewBegin);
		Event.SetDuration(bState ? NewEnd - NewBegin : 0.f);
		Event.TriggerTimeOffset = GetTriggerTimeOffsetForType(Target->CalculateOffsetForNotify(NewBegin));
		Event.EndTriggerTimeOffset = bState ? GetTriggerTimeOffsetForType(Target->CalculateOffsetForNotify(NewEnd)) : 0.f;
		Event.Guid = FGuid::NewGuid();
		Target->Notifies.Add(Event);
	}
	Target->SortNotifies();
	Target->RefreshCacheData();
	Target->MarkPackageDirty();
	return bSuccess;
}

FString UPDAnimationAuthoringLibrary::RetimeToFrameRate(UAnimSequence* Sequence, FFrameRate FrameRate)
{
	const IAnimationDataModel* Model = Sequence ? Sequence->GetDataModel() : nullptr;
	if (!Model || !Sequence->GetSkeleton()) return TEXT("An animation sequence with a skeleton is required.");
	// The controller only changes a populated model's rate by multiples or factors; ResetModel leaves it at 30 fps.
	const FFrameRate ResetRate(30, 1);
	if (!FrameRate.IsValid() || !(FrameRate.IsMultipleOf(ResetRate) || FrameRate.IsFactorOf(ResetRate)))
		return FString::Printf(TEXT("%s is not a multiple or factor of 30 fps."), *FrameRate.ToPrettyText().ToString());
	const FFrameRate SourceRate = Model->GetFrameRate();
	if (SourceRate == FrameRate) return FString();
	if (Model->GetNumberOfTransformCurves() > 0 || Model->GetAttributes().Num() > 0
		|| !Sequence->Notifies.IsEmpty() || !Sequence->AuthoredSyncMarkers.IsEmpty())
		return TEXT("Notifies, sync markers, transform curves and attributes are not retimed by this function.");
	const int32 NumFrames = Model->GetNumberOfFrames();
	const double OldLength = Model->GetPlayLength();
	if (NumFrames < 1 || OldLength <= 0.0) return TEXT("The sequence has no frames to retime.");
	// New length over old length. Applying the same factor to RateScale keeps the playback time of every key.
	const double TimeScale = FrameRate.AsSeconds(NumFrames) / OldLength;

	TArray<FName> Names;
	Model->GetBoneTrackNames(Names);
	if (Names.IsEmpty()) return TEXT("The sequence has no bone tracks.");
	const FReferenceSkeleton& RefSkeleton = Sequence->GetSkeleton()->GetReferenceSkeleton();
	// Compressed root extraction requires the root track to be first.
	Names.Sort([&RefSkeleton](FName A, FName B) { return RefSkeleton.FindBoneIndex(A) < RefSkeleton.FindBoneIndex(B); });
	TMap<FName, TArray<FTransform>> Tracks;
	for (FName Name : Names)
	{
		TArray<FTransform>& Keys = Tracks.Add(Name);
		Model->GetBoneTrackTransforms(Name, Keys);
		if (Keys.Num() != Model->GetNumberOfKeys()) return FString::Printf(TEXT("Track %s has %d keys, expected %d."),
			*Name.ToString(), Keys.Num(), Model->GetNumberOfKeys());
	}
	struct FCurveCopy
	{
		FAnimationCurveIdentifier Id;
		int32 Flags;
		FLinearColor Color;
		FString Comment;
		FCurveAttributes Attributes;
		TArray<FRichCurveKey> Keys;
	};
	TArray<FCurveCopy> Curves;
	for (const FFloatCurve& Curve : Model->GetFloatCurves())
	{
		FCurveAttributes Attributes;
		Attributes.SetPreExtrapolation(Curve.FloatCurve.PreInfinityExtrap).SetPostExtrapolation(Curve.FloatCurve.PostInfinityExtrap);
		TArray<FRichCurveKey> Keys = Curve.FloatCurve.GetCopyOfKeys();
		for (FRichCurveKey& Key : Keys)
		{
			// Scaling the time axis divides slopes; a weighted handle keeps its value extent and scales its time extent.
			auto WeightScale = [TimeScale](float Tangent)
			{
				const double Squared = double(Tangent) * double(Tangent);
				return float(FMath::Sqrt((TimeScale * TimeScale + Squared) / (1.0 + Squared)));
			};
			if (Key.TangentWeightMode == RCTWM_WeightedArrive || Key.TangentWeightMode == RCTWM_WeightedBoth)
				Key.ArriveTangentWeight *= WeightScale(Key.ArriveTangent);
			if (Key.TangentWeightMode == RCTWM_WeightedLeave || Key.TangentWeightMode == RCTWM_WeightedBoth)
				Key.LeaveTangentWeight *= WeightScale(Key.LeaveTangent);
			Key.Time = float(Key.Time * TimeScale);
			Key.ArriveTangent = float(Key.ArriveTangent / TimeScale);
			Key.LeaveTangent = float(Key.LeaveTangent / TimeScale);
		}
		Curves.Add({FAnimationCurveIdentifier(Curve.GetName(), ERawCurveTrackTypes::RCT_Float), Curve.GetCurveTypeFlags(),
			Curve.GetColor(), Curve.Comment, Attributes, MoveTemp(Keys)});
	}
	const float RateScale = float(Sequence->RateScale * TimeScale);

	Sequence->Modify();
	IAnimationDataController& Controller = Sequence->GetController();
	Controller.OpenBracket(FText::FromString(TEXT("Retime animation frame rate")), false);
	Controller.ResetModel(false);
	Controller.SetFrameRate(FrameRate, false);
	Controller.SetNumberOfFrames(FFrameNumber(NumFrames), false);
	bool bSuccess = true;
	for (FName Name : Names)
	{
		TArray<FVector3f> Positions, Scales;
		TArray<FQuat4f> Rotations;
		for (const FTransform& Key : Tracks.FindChecked(Name))
		{
			Positions.Add(FVector3f(Key.GetTranslation()));
			Rotations.Add(FQuat4f(Key.GetRotation()));
			Scales.Add(FVector3f(Key.GetScale3D()));
		}
		bSuccess &= Controller.AddBoneCurve(Name, false);
		bSuccess &= Controller.SetBoneTrackKeys(Name, Positions, Rotations, Scales, false);
	}
	for (const FCurveCopy& Curve : Curves)
	{
		bSuccess &= Controller.AddCurve(Curve.Id, Curve.Flags, false);
		bSuccess &= Controller.SetCurveKeys(Curve.Id, Curve.Keys, false);
		bSuccess &= Controller.SetCurveAttributes(Curve.Id, Curve.Attributes, false);
		bSuccess &= Controller.SetCurveColor(Curve.Id, Curve.Color, false);
		bSuccess &= Controller.SetCurveComment(Curve.Id, Curve.Comment, false);
	}
	// Populated makes the sequence sample at the model's new rate instead of the previous one.
	Controller.NotifyPopulated();
	Controller.CloseBracket(false);
	Sequence->RateScale = RateScale;
	Sequence->RefreshCacheData();
	Sequence->UpdateRetargetSourceAssetData();
	Sequence->MarkPackageDirty();
	if (!bSuccess || Model->GetFrameRate() != FrameRate || Model->GetNumberOfFrames() != NumFrames
		|| Sequence->GetSamplingFrameRate() != FrameRate)
		return TEXT("The controller rejected part of the rebuild; the sequence is modified and should be reloaded unsaved.");
	return FString();
}

int32 UPDAnimationAuthoringLibrary::CopyTraversalAttachmentTrack(UAnimSequence* Source, UAnimSequence* Target)
{
	if (!Source || !Target || !Source->GetDataModel() || !Target->GetDataModel()) return -1;
	const FName Bone(TEXT("attach"));
	if (!Source->GetDataModel()->IsValidBoneTrackName(Bone)) return 0;
	const int32 SourceBone = Source->GetSkeleton()->GetReferenceSkeleton().FindBoneIndex(Bone);
	if (SourceBone == INDEX_NONE || Target->GetSkeleton()->GetReferenceSkeleton().FindBoneIndex(Bone) == INDEX_NONE) return -1;
	TArray<FTransform> Keys;
	Source->GetDataModel()->GetBoneTrackTransforms(Bone, Keys);
	const FTransform Ref = Source->GetSkeleton()->GetReferenceSkeleton().GetRefBonePose()[SourceBone];
	if (!Keys.ContainsByPredicate([&Ref](const FTransform& Key) { return !Key.Equals(Ref, 0.0001); })) return 0;
	if (Keys.Num() != Target->GetDataModel()->GetNumberOfKeys()) return -1;
	TArray<FVector3f> Positions, Scales;
	TArray<FQuat4f> Rotations;
	for (const FTransform& Key : Keys)
	{
		Positions.Add(FVector3f(Key.GetTranslation()));
		Rotations.Add(FQuat4f(Key.GetRotation()));
		Scales.Add(FVector3f(Key.GetScale3D()));
	}
	IAnimationDataController& Controller = Target->GetController();
	Controller.OpenBracket(FText::FromString(TEXT("Preserve GASP attachment marker")), false);
	if (!Target->GetDataModel()->IsValidBoneTrackName(Bone)) Controller.AddBoneCurve(Bone, false);
	const bool bSet = Controller.SetBoneTrackKeys(Bone, Positions, Rotations, Scales, false);
	Controller.CloseBracket(false);
	Target->UpdateRetargetSourceAssetData();
	return bSet ? 1 : -1;
}

int32 UPDAnimationAuthoringLibrary::RemapAssetReferences(UObject* Asset, const TMap<UObject*, UObject*>& Replacements)
{
	if (!IsValid(Asset) || !IsInGameThread() || !Asset->GetOutermost()->GetName().StartsWith(TEXT("/Game/PADO/"))) return -1;
	TArray<UObject*> Objects;
	GetObjectsWithOuter(Asset->GetOutermost(), Objects, true);
	int32 Count = 0;
	for (UObject* Object : Objects)
	{
		FArchiveReplaceObjectRef<UObject> Archive(Object, Replacements,
			EArchiveReplaceObjectFlags::IgnoreOuterRef | EArchiveReplaceObjectFlags::IgnoreArchetypeRef);
		Count += Archive.GetCount();
	}
	if (Count) Asset->MarkPackageDirty();
	if (UMirrorDataTable* Mirror = Cast<UMirrorDataTable>(Asset))
	{
		// Source rows do not cover MetaHuman corrective bones or the new IK helpers.
		// Retain authored curve/notify pairs and add target bone pairs using its existing rules.
		Mirror->UpdateFromFindReplaceExpressions(UMirrorDataTable::FFindReplaceOptions::AddMissingOnly().WithNotification(false));
	}
	return Count;
}

FString UPDAnimationAuthoringLibrary::ConfigureNativeSkeleton(USkeleton* Source, USkeleton* Target)
{
	if (!Source || !Target || Source == Target) return TEXT("Distinct source and target skeletons are required.");
	TArray<FName> InvalidVirtualBones;
	for (const FVirtualBone& Bone : Target->GetVirtualBones())
		if (Target->GetReferenceSkeleton().FindBoneIndex(Bone.SourceBoneName) == INDEX_NONE
			|| Target->GetReferenceSkeleton().FindBoneIndex(Bone.TargetBoneName) == INDEX_NONE)
			InvalidVirtualBones.Add(Bone.VirtualBoneName);
	if (!InvalidVirtualBones.IsEmpty()) Target->RemoveVirtualBones(InvalidVirtualBones);
	// MetaHuman has deforming feet/hands but no mannequin IK helper bones. Virtual
	// helpers follow the final target pose and retain the GASP foot-placement stage.
	const TPair<FName, FName> Helpers[] = {
		{TEXT("ik_foot_root"), TEXT("root")}, {TEXT("ik_foot_l"), TEXT("foot_l")},
		{TEXT("ik_foot_r"), TEXT("foot_r")}, {TEXT("ik_hand_root"), TEXT("root")},
		{TEXT("ik_hand_gun"), TEXT("hand_r")}, {TEXT("ik_hand_l"), TEXT("hand_l")},
		{TEXT("ik_hand_r"), TEXT("hand_r")}};
	for (const auto& Helper : Helpers)
	{
		const FName Name(*(TEXT("VB ") + Helper.Key.ToString()));
		if (Target->GetReferenceSkeleton().FindBoneIndex(Name) == INDEX_NONE)
			if (!Target->AddNewNamedVirtualBone(
				Helper.Key == TEXT("ik_hand_root") || Helper.Key == TEXT("ik_hand_gun") ? FName(TEXT("pelvis")) : FName(TEXT("root")), Helper.Value, Name))
				return TEXT("Cannot create MetaHuman IK helper: ") + Name.ToString();
	}
	for (const FVirtualBone& Bone : Source->GetVirtualBones())
	{
		if (Target->GetReferenceSkeleton().FindBoneIndex(Bone.SourceBoneName) == INDEX_NONE
			|| Target->GetReferenceSkeleton().FindBoneIndex(Bone.TargetBoneName) == INDEX_NONE) continue;
		if (Target->GetReferenceSkeleton().FindBoneIndex(Bone.VirtualBoneName) != INDEX_NONE) continue;
		if (!Target->AddNewNamedVirtualBone(Bone.SourceBoneName, Bone.TargetBoneName, Bone.VirtualBoneName))
			return TEXT("Cannot create virtual bone: ") + Bone.VirtualBoneName.ToString();
	}
	for (const FAnimSlotGroup& Group : Source->GetSlotGroups())
		for (FName Slot : Group.SlotNames) Target->SetSlotGroupName(Slot, Group.GroupName);
	const FReferenceSkeleton& SourceRefSkeleton = Source->GetReferenceSkeleton();
	const FReferenceSkeleton& TargetRefSkeleton = Target->GetReferenceSkeleton();
	for (const UBlendProfile* Profile : Source->BlendProfiles)
	{
		if (!Profile) continue;
		UBlendProfile* Copy = Target->GetBlendProfile(Profile->GetFName());
		if (!Copy) Copy = Target->CreateNewBlendProfile(Profile->GetFName());
		Copy->Mode = Profile->Mode;
		Copy->ProfileEntries.Reset();
		for (const FBlendProfileBoneEntry& Entry : Profile->ProfileEntries)
		{
			int32 Bone = Target->GetReferenceSkeleton().FindBoneIndex(Entry.BoneReference.BoneName);
			if (Bone == INDEX_NONE && Entry.BoneReference.BoneName.ToString().StartsWith(TEXT("ik_")))
				Bone = Target->GetReferenceSkeleton().FindBoneIndex(FName(*(TEXT("VB ") + Entry.BoneReference.BoneName.ToString())));
			// Mannequin-only attachment bones (for example weapon_r) have no
			// deforming counterpart on MetaHuman and therefore no target weight.
			if (Bone == INDEX_NONE) continue;
			Copy->SetBoneBlendScale(Bone, Entry.BlendScale, false, true);
		}
		if (Copy->IsBlendMask())
		{
			// Missing mask entries mean zero, not parent inheritance. Target-only
			// deformation bones must follow their parent's pose selection; otherwise
			// an aimed arm is mixed with corrective/twist bones from locomotion.
			// Reference-skeleton order guarantees that each parent is already complete.
			for (int32 Bone = 0; Bone < TargetRefSkeleton.GetNum(); ++Bone)
			{
				const FName BoneName = TargetRefSkeleton.GetBoneName(Bone);
				FString SourceBoneName = BoneName.ToString();
				if (SourceBoneName.StartsWith(TEXT("VB ik_"))) SourceBoneName.RightChopInline(3);
				// Keep source bones' authored exclusions, including implicit zero, and
				// the existing mannequin IK-to-virtual-bone mapping unchanged.
				if (SourceRefSkeleton.FindBoneIndex(FName(*SourceBoneName)) != INDEX_NONE) continue;
				const int32 Parent = TargetRefSkeleton.GetParentIndex(Bone);
				if (Parent != INDEX_NONE)
					Copy->SetBoneBlendScale(Bone, Copy->GetBoneBlendScale(Parent), false, true);
			}
		}
	}
	Target->MarkPackageDirty();
	return FString();
}

FString UPDAnimationAuthoringLibrary::PromoteMetaHumanBody(UBlueprint* Blueprint)
{
	if (!Blueprint || !Blueprint->GeneratedClass || !Blueprint->SimpleConstructionScript) return TEXT("Player Blueprint is required.");
	ACharacter* Defaults = Cast<ACharacter>(Blueprint->GeneratedClass->GetDefaultObject());
	USkeletalMeshComponent* Mesh = Defaults ? Defaults->GetMesh() : nullptr;
	USimpleConstructionScript* SCS = Blueprint->SimpleConstructionScript;
	USCS_Node* BodyNode = nullptr;
	for (USCS_Node* Node : SCS->GetAllNodes())
		if (Node->GetVariableName() == TEXT("Body")) BodyNode = Node;
	USkeletalMeshComponent* Body = BodyNode ? Cast<USkeletalMeshComponent>(BodyNode->ComponentTemplate) : nullptr;
	if (!Mesh || !Body || !Body->GetSkeletalMeshAsset()) return TEXT("Native Mesh and authored Body are required.");
	if (!Body->GetRelativeTransform().Equals(FTransform::Identity)) return TEXT("Review non-identity Body transform before promotion.");
	Blueprint->Modify();
	Mesh->Modify();
	Mesh->SetSkeletalMeshAsset(Body->GetSkeletalMeshAsset());
	Mesh->SetAnimInstanceClass(Body->GetAnimClass());
	Mesh->SetPhysicsAsset(Body->GetPhysicsAsset());
	Mesh->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	Mesh->SetCollisionObjectType(ECC_Pawn);
	Mesh->SetCollisionResponseToAllChannels(ECR_Ignore);
	Mesh->SetCollisionResponseToChannel(ECC_GameTraceChannel1, ECR_Block);
	Mesh->SetVisibility(true);
	Mesh->SetHiddenInGame(false);
	Mesh->SetDisablePostProcessBlueprint(false);
	Mesh->OverrideMaterials = Body->OverrideMaterials;
	Mesh->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
	// Each former direct child becomes a root SCS node attached to the inherited Mesh.
	const TArray<USCS_Node*> Children = BodyNode->GetChildNodes();
	for (USCS_Node* Child : Children)
	{
		BodyNode->RemoveChildNode(Child, false);
		Child->SetParent(Mesh);
		SCS->AddNode(Child);
	}
	TArray<UEdGraph*> Graphs;
	Blueprint->GetAllGraphs(Graphs);
	for (UEdGraph* Graph : Graphs)
		for (UEdGraphNode* Node : Graph->Nodes)
			if (UK2Node_VariableGet* Get = Cast<UK2Node_VariableGet>(Node);
				Get && Get->VariableReference.IsSelfContext() && Get->GetVarName() == TEXT("Body"))
			{
				// Preserve existing links and pin identity while rebinding the component member.
				Get->VariableReference.SetSelfMember(TEXT("Mesh"));
				for (UEdGraphPin* Pin : Get->Pins) if (Pin && Pin->PinName == TEXT("Body")) Pin->PinName = TEXT("Mesh");
				Get->ReconstructNode();
			}
	SCS->RemoveNode(BodyNode);
	FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(Blueprint);
	return FString();
}

int32 UPDAnimationAuthoringLibrary::BuildPoseSearchIndex(UPoseSearchDatabase* Database)
{
	if (!Database) return -1;
	using namespace UE::PoseSearch;
	const EAsyncBuildIndexResult Result = FAsyncPoseSearchDatabasesManagement::RequestAsyncBuildIndex(Database,
		ERequestAsyncBuildFlag::NewRequest | ERequestAsyncBuildFlag::WaitForCompletion);
	return Result == EAsyncBuildIndexResult::Success ? Database->GetSearchIndex().GetNumPoses() : -1;
}

bool UPDAnimationAuthoringLibrary::SetBlendMask(USkeleton* Skeleton, FName MaskName, const TMap<FName, float>& SubtreeWeights, FString& OutError)
{
	OutError.Reset();
	if (!IsValid(Skeleton) || MaskName.IsNone() || SubtreeWeights.IsEmpty())
	{
		OutError = TEXT("A skeleton, a mask name and at least one bone weight are required.");
		return false;
	}

	const FReferenceSkeleton& RefSkeleton = Skeleton->GetReferenceSkeleton();
	TArray<TPair<int32, float>> Entries;
	for (const TPair<FName, float>& Weight : SubtreeWeights)
	{
		const int32 BoneIndex = RefSkeleton.FindBoneIndex(Weight.Key);
		if (BoneIndex == INDEX_NONE || Weight.Value < 0.0f || Weight.Value > 1.0f)
		{
			OutError = FString::Printf(TEXT("Bone %s is missing or its weight %f is outside 0..1."), *Weight.Key.ToString(), Weight.Value);
			return false;
		}
		Entries.Emplace(BoneIndex, Weight.Value);
	}
	// Parents precede children in the reference skeleton, so bone order lets deeper entries override.
	Entries.Sort([](const TPair<int32, float>& A, const TPair<int32, float>& B) { return A.Key < B.Key; });

	UBlendProfile* Mask = Skeleton->GetBlendProfile(MaskName);
	if (Mask && !Mask->IsBlendMask())
	{
		OutError = FString::Printf(TEXT("%s is an existing blend profile that is not a blend mask."), *MaskName.ToString());
		return false;
	}
	if (!Mask)
	{
		Mask = Skeleton->CreateNewBlendProfile(MaskName);
		// The skeleton editor fixes a profile's mode when it creates it; masks never change mode afterwards.
		Mask->Mode = EBlendProfileMode::BlendMask;
	}

	Mask->Modify();
	// UBlendProfile::ClearEntries is not exported from the Engine module.
	Mask->ProfileEntries.Reset();
	for (const TPair<int32, float>& Entry : Entries)
	{
		Mask->SetBoneBlendScale(Entry.Key, Entry.Value, true, true);
	}
	return true;
}

TMap<FName, float> UPDAnimationAuthoringLibrary::GetBlendProfileWeights(USkeleton* Skeleton, FName ProfileName)
{
	TMap<FName, float> Weights;
	const UBlendProfile* Profile = IsValid(Skeleton) ? Skeleton->GetBlendProfile(ProfileName) : nullptr;
	for (int32 Index = 0; Profile && Index < Profile->GetNumBlendEntries(); ++Index)
	{
		const FBlendProfileBoneEntry& Entry = Profile->GetEntry(Index);
		Weights.Add(Entry.BoneReference.BoneName, Entry.BlendScale);
	}
	return Weights;
}


TArray<UObject*> UPDAnimationAuthoringLibrary::GetDatabaseAnimationAssets(UPoseSearchDatabase* Database)
{
	TArray<UObject*> Assets;
	if (Database)
	{
		for (int32 Index = 0; Index < Database->GetNumAnimationAssets(); ++Index)
		{
			Assets.Add(Database->GetAnimationAsset(Index));
		}
	}
	return Assets;
}

FString UPDAnimationAuthoringLibrary::SetEnumBranchChooser(UChooserTable* Chooser, FName EnumProperty,
	const TMap<FName, UChooserTable*>& Branches, UChooserTable* Fallback)
{
	if (!IsValid(Chooser) || Chooser->GetRootChooser() != Chooser || EnumProperty.IsNone() || Branches.IsEmpty()
		|| !IsValid(Fallback) || Fallback == Chooser)
	{
		return TEXT("Expected a root chooser, an enum property, branches and a separate fallback chooser.");
	}
	for (const FInstancedStruct& Result : Chooser->ResultsStructs)
	{
		if (Result.GetPtr<FNestedChooser>())
		{
			return TEXT("The chooser has nested tables; rebuilding it would orphan them.");
		}
	}
	const TConstArrayView<FInstancedStruct> ContextData = Chooser->GetContextData();
	const FContextObjectTypeClass* Context = ContextData.Num() > 0 ? ContextData[0].GetPtr<FContextObjectTypeClass>() : nullptr;
	const FEnumProperty* Property = Context && Context->Class ? FindFProperty<FEnumProperty>(Context->Class, EnumProperty) : nullptr;
	UEnum* Enum = Property ? Property->GetEnum() : nullptr;
	if (!Enum)
	{
		return FString::Printf(TEXT("The chooser's context object has no enum property %s."), *EnumProperty.ToString());
	}

	TArray<TPair<int64, UChooserTable*>> Rows;
	for (const TPair<FName, UChooserTable*>& Branch : Branches)
	{
		const int64 Value = Enum->GetValueByName(FName(Enum->GenerateFullEnumName(*Branch.Key.ToString())));
		if (Value == INDEX_NONE || !IsValid(Branch.Value) || Branch.Value == Chooser)
		{
			return FString::Printf(TEXT("Branch %s is not a %s value or has no separate chooser."), *Branch.Key.ToString(), *Enum->GetName());
		}
		Rows.Emplace(Value, Branch.Value);
	}
	Rows.Sort([](const TPair<int64, UChooserTable*>& A, const TPair<int64, UChooserTable*>& B) { return A.Key < B.Key; });

	FEnumContextProperty Input;
	Input.Binding.PropertyBindingChain = { EnumProperty };
	Input.Binding.ContextIndex = 0;
	Input.Binding.DisplayName = EnumProperty.ToString();
	Input.Binding.Enum = Enum;
	FInstancedStruct ColumnData;
	ColumnData.InitializeAs<FEnumColumn>();
	FEnumColumn& Column = ColumnData.GetMutable<FEnumColumn>();
	Column.InputValue.InitializeAs<FEnumContextProperty>(Input);
	TArray<FInstancedStruct> Results;
	for (const TPair<int64, UChooserTable*>& Row : Rows)
	{
		FChooserEnumRowData Cell;
		Cell.ValueName = FName(*Enum->GetNameStringByValue(Row.Key));
		Cell.Comparison = EEnumColumnCellValueComparison::MatchEqual;
		Cell.Value = static_cast<uint8>(Row.Key);
		Column.RowValues.Add(Cell);
		FInstancedStruct& Result = Results.AddDefaulted_GetRef();
		Result.InitializeAs<FEvaluateChooser>();
		Result.GetMutable<FEvaluateChooser>().Chooser = Row.Value;
	}

	Chooser->Modify();
	Chooser->ColumnsStructs.Reset();
	Chooser->ColumnsStructs.Add(MoveTemp(ColumnData));
	Chooser->ResultsStructs = MoveTemp(Results);
	Chooser->DisabledRows.Init(false, Rows.Num());
	Chooser->FallbackResult.InitializeAs<FEvaluateChooser>();
	Chooser->FallbackResult.GetMutable<FEvaluateChooser>().Chooser = Fallback;
	Chooser->Compile(true);
	Chooser->PopulateCookedData(false);
	Chooser->MarkPackageDirty();
	return FString();
}
