#include "TBSAnim.h"

#include "Animation/AnimNodeBase.h"
#include "Animation/AnimSequence.h"
#include "AnimationRuntime.h"
#include "Components/SkeletalMeshComponent.h"
#include "TwoBoneIK.h"

namespace
{
	const FName SpineBones[] = { TEXT("spine_01"), TEXT("spine_02"), TEXT("spine_03") };
	const FName ArmBones[] = { TEXT("upperarm_l"), TEXT("lowerarm_l"), TEXT("hand_l"), TEXT("hand_r") };

	/** A bone's place in the body's own space. */
	FTransform InBody(const FCompactPose& Pose, FCompactPoseBoneIndex Bone)
	{
		FTransform Place = Pose[Bone];
		for (FCompactPoseBoneIndex Up = Pose.GetParentBoneIndex(Bone); Up.IsValid(); Up = Pose.GetParentBoneIndex(Up)) Place *= Pose[Up];
		return Place;
	}

	void Sample(const FTBSClip& Item, FPoseContext& Out)
	{
		FAnimationPoseData Data(Out);
		Item.Clip->GetAnimationPose(Data, FAnimExtractContext(double(Item.Time), false, FDeltaTimeRecord(), Item.bLoop));
		const FCompactPoseBoneIndex Root(0);
		if (Item.bLockRoot && Out.Pose.GetNumBones()) Out.Pose[Root] = Out.Pose.GetRefPose(Root);
	}

	void Stack(const TArray<FTBSClip>& Clips, FPoseContext& Out)
	{
		Sample(Clips[0], Out);
		for (int32 Index = 1; Index < Clips.Num(); ++Index)
		{
			FPoseContext Next(Out);
			Sample(Clips[Index], Next);
			FAnimationPoseData Under(Out);
			const FAnimationPoseData Over(Next);
			const float Eased = FMath::SmoothStep(0.f, 1.f, Clips[Index].Weight);
			FAnimationRuntime::BlendTwoPosesTogetherInPlace(Under, Over, 1 - Eased);
		}
	}

	void Advance(FTBSClip& Item, float DeltaTime)
	{
		const float Length = Item.Clip->GetPlayLength();
		Item.Time += DeltaTime * Item.Rate;
		Item.Time = Item.bLoop ? FMath::Fmod(Item.Time + Length, Length) : FMath::Min(Item.Time, Length);
	}
}

void FTBSTrack::Play(UAnimSequence* Clip, float Fade, bool bLoop, float Rate, bool bRestart, bool bLockRoot)
{
	if (!Clip) return;
	if (Clips.Num() && Clips.Last().Clip == Clip && !bRestart)
	{
		Clips.Last().Rate = Rate;
		return;
	}
	FTBSClip Item;
	Item.Clip = Clip;
	Item.Weight = Clips.IsEmpty() ? 1 : 0;
	Item.Rate = Rate;
	Item.Fade = FMath::Max(Fade, 0.01f);
	Item.bLoop = bLoop;
	Item.bLockRoot = bLockRoot;
	// Carry the stride over, so a change of direction does not start on the wrong foot.
	if (bLoop && Clips.Num() && Clips.Last().bLoop)
		Item.Time = Clips.Last().Time / Clips.Last().Clip->GetPlayLength() * Clip->GetPlayLength();
	Clips.Add(Item);
	if (Clips.Num() > 5) Clips.RemoveAt(0);
}

void FTBSTrack::Tick(float DeltaTime)
{
	for (FTBSClip& Item : Clips)
	{
		Advance(Item, DeltaTime);
		Item.Weight = FMath::Min(1.f, Item.Weight + DeltaTime / Item.Fade);
	}
	while (Clips.Num() > 1 && Clips.Last().Weight >= 1) Clips.RemoveAt(0);
}

float FTBSTrack::Left() const
{
	if (Clips.IsEmpty() || Clips.Last().bLoop) return 0;
	return (Clips.Last().Clip->GetPlayLength() - Clips.Last().Time) / FMath::Max(0.01f, Clips.Last().Rate);
}

void FTBSPose::Tick(float DeltaTime)
{
	Base.Tick(DeltaTime);
	Upper.Tick(DeltaTime);
	for (FTBSClip& Item : Extra) Advance(Item, DeltaTime);
	Extra.RemoveAll([](const FTBSClip& Item) { return Item.Time >= Item.Clip->GetPlayLength(); });
}

void FTBSPose::Add(UAnimSequence* Clip, float Weight, float Rate)
{
	if (!Clip) return;
	Extra.RemoveAll([Clip](const FTBSClip& Item) { return Item.Clip == Clip; });
	FTBSClip& Item = Extra.AddDefaulted_GetRef();
	Item.Clip = Clip;
	Item.Weight = Weight;
	Item.Rate = Rate;
	Item.bLoop = false;
	Item.bLockRoot = false;
}

void FTBSAnimProxy::PreUpdate(UAnimInstance* Instance, float DeltaSeconds)
{
	FAnimInstanceProxy::PreUpdate(Instance, DeltaSeconds);
	Pose = CastChecked<UTBSAnim>(Instance)->Pose;
}

void FTBSAnimProxy::CacheBones()
{
	FAnimInstanceProxy::CacheBones();
	const FBoneContainer& Bones = GetRequiredBones();
	if (!Bones.IsValid() || (Serial == Bones.GetSerialNumber() && Mask.Num() == Bones.GetCompactPoseNumBones())) return;
	Serial = Bones.GetSerialNumber();
	Mask.Init(0, Bones.GetCompactPoseNumBones());
	const auto Find = [&Bones](TArrayView<const FName> Names, TArray<FCompactPoseBoneIndex>& Out)
	{
		Out.Reset();
		for (const FName& Name : Names)
		{
			const int32 Found = Bones.GetPoseBoneIndexForBoneName(Name);
			if (Found == INDEX_NONE) continue;
			const FCompactPoseBoneIndex Bone = Bones.MakeCompactPoseIndex(FMeshPoseBoneIndex(Found));
			if (Bone.IsValid()) Out.Add(Bone);
		}
	};
	Find(SpineBones, Spine);
	Find(ArmBones, Arms);
	// The upper body takes over gradually along the spine.
	for (int32 Index = 0; Index < Mask.Num(); ++Index)
	{
		const FCompactPoseBoneIndex Bone(Index);
		const int32 Joint = Spine.Find(Bone);
		if (Joint != INDEX_NONE) Mask[Index] = float(Joint + 1) / Spine.Num();
		else if (Index > 0) Mask[Index] = Mask[Bones.GetParentBoneIndex(Bone).GetInt()];
	}
}

void FTBSAnimProxy::Bend(FCompactPose& Out) const
{
	if (Spine.IsEmpty() || (FMath::IsNearlyZero(Pose.Pitch, 0.01f) && FMath::IsNearlyZero(Pose.Yaw, 0.01f))) return;
	// The body faces +Y in its own space, so +X is the axis that raises the aim.
	const FQuat Part = FQuat(FVector::ZAxisVector, FMath::DegreesToRadians(Pose.Yaw / Spine.Num()))
		* FQuat(FVector::XAxisVector, FMath::DegreesToRadians(Pose.Pitch / Spine.Num()));
	for (const FCompactPoseBoneIndex Bone : Spine)
	{
		FQuat Above = FQuat::Identity;
		for (FCompactPoseBoneIndex Up = Out.GetParentBoneIndex(Bone); Up.IsValid(); Up = Out.GetParentBoneIndex(Up))
			Above = Out[Up].GetRotation() * Above;
		Out[Bone].SetRotation((Above.Inverse() * Part * Above * Out[Bone].GetRotation()).GetNormalized());
	}
}

void FTBSAnimProxy::HoldGun(FCompactPose& Out, const FCompactPose& Aim) const
{
	if (Arms.Num() != 4) return;
	// The gun is fixed to the right hand, so the left hand's place on it never changes relative to that hand.
	const FTransform Goal = InBody(Aim, Arms[2]).GetRelativeTransform(InBody(Aim, Arms[3])) * InBody(Out, Arms[3]);
	const FTransform Shoulder = InBody(Out, Out.GetParentBoneIndex(Arms[0]));
	FTransform Upper = InBody(Out, Arms[0]), Fore = InBody(Out, Arms[1]), Hand = InBody(Out, Arms[2]);
	AnimationCore::SolveTwoBoneIK(Upper, Fore, Hand, Fore.GetLocation(), Goal.GetLocation(), false, 1, 1);
	Hand.SetRotation(Goal.GetRotation());
	const FTransform Local[] = { Upper.GetRelativeTransform(Shoulder), Fore.GetRelativeTransform(Upper), Hand.GetRelativeTransform(Fore) };
	for (int32 Index = 0; Index < 3; ++Index)
		Out[Arms[Index]].SetRotation(FQuat::Slerp(Out[Arms[Index]].GetRotation(), Local[Index].GetRotation(), Pose.Reach).GetNormalized());
}

bool FTBSAnimProxy::Evaluate(FPoseContext& Output)
{
	if (Pose.Base.Clips.IsEmpty())
	{
		Output.ResetToRefPose();
		return true;
	}
	Stack(Pose.Base.Clips, Output);
	if ((Pose.UpperWeight > 0 || Pose.Reach > 0) && Pose.Upper.Clips.Num() && Mask.Num() == Output.Pose.GetNumBones())
	{
		// Blend directions in the body's space, so a swaying hip does not swing the gun.
		FPoseContext Upper(Output);
		Stack(Pose.Upper.Clips, Upper);
		if (Pose.Reach > 0) HoldGun(Output.Pose, Upper.Pose);
		FAnimationRuntime::ConvertPoseToMeshRotation(Output.Pose);
		FAnimationRuntime::ConvertPoseToMeshRotation(Upper.Pose);
		for (const FCompactPoseBoneIndex Bone : Output.Pose.ForEachBoneIndex())
		{
			const float Weight = Mask[Bone.GetInt()] * Pose.UpperWeight;
			if (Weight > 0) Output.Pose[Bone].BlendWith(Upper.Pose[Bone], Weight);
		}
		FAnimationRuntime::ConvertMeshRotationPoseToLocalSpace(Output.Pose);
	}
	for (const FTBSClip& Item : Pose.Extra)
	{
		if (!Item.Clip->IsValidAdditive()) continue;
		FPoseContext Extra(Output, true);
		Sample(Item, Extra);
		FAnimationPoseData Under(Output);
		const FAnimationPoseData Over(Extra);
		FAnimationRuntime::AccumulateAdditivePose(Under, Over, Item.Weight, Item.Clip->GetAdditiveAnimType());
	}
	Bend(Output.Pose);
	Output.Pose.NormalizeRotations();
	return true;
}

void TBSCollapse(USkeletalMeshComponent* Body, const FVector& Push)
{
	Body->SetCollisionProfileName(TEXT("Ragdoll"));
	Body->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);
	Body->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
	Body->SetCollisionResponseToChannel(ECC_Visibility, ECR_Ignore);
	Body->SetSimulatePhysics(true);
	Body->WakeAllRigidBodies();
	Body->SetAllPhysicsLinearVelocity(Push, true);
}
