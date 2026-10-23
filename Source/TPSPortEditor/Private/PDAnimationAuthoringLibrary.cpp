#include "PDAnimationAuthoringLibrary.h"
#include "Animation/BlendProfile.h"
#include "Animation/Skeleton.h"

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
