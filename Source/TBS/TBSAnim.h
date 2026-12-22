#pragma once

#include "Animation/AnimInstance.h"
#include "Animation/AnimInstanceProxy.h"
#include "CoreMinimal.h"
#include "TBSAnim.generated.h"

class UAnimSequence;
class USkeletalMeshComponent;

/** One clip in a stack. Its weight says how far it covers the ones before it. */
struct FTBSClip
{
	UAnimSequence* Clip = nullptr;
	float Time = 0, Weight = 1, Rate = 1, Fade = 0.2f;
	bool bLoop = true;
	/** Hold the root bone still: the character's own movement carries the body. */
	bool bLockRoot = true;
};

/** A stack of clips that fades to whichever was played last. The clips are kept loaded by ATBSCity. */
struct FTBSTrack
{
	TArray<FTBSClip> Clips;

	void Play(UAnimSequence* Clip, float Fade = 0.2f, bool bLoop = true, float Rate = 1, bool bRestart = false, bool bLockRoot = true);
	void Tick(float DeltaTime);
	void Clear() { Clips.Reset(); }
	/** Seconds left in a clip that plays once. */
	float Left() const;
};

/** What the character wants to look like this frame. */
struct FTBSPose
{
	FTBSTrack Base;
	/** Covers the body from the waist up. */
	FTBSTrack Upper;
	float UpperWeight = 0;
	/** How far the left hand is pulled to where it holds the gun in the upper body's clip. */
	float Reach = 0;
	/** Short additive clips on top, such as recoil. */
	TArray<FTBSClip> Extra;
	/** Bend of the spine to follow the aim, in degrees. Up and right are positive. */
	float Pitch = 0, Yaw = 0;

	void Tick(float DeltaTime);
	void Add(UAnimSequence* Clip, float Weight = 1, float Rate = 1);
};

struct FTBSAnimProxy : public FAnimInstanceProxy
{
	FTBSAnimProxy() = default;
	explicit FTBSAnimProxy(UAnimInstance* Instance) : FAnimInstanceProxy(Instance) {}

protected:
	virtual void PreUpdate(UAnimInstance* Instance, float DeltaSeconds) override;
	virtual void CacheBones() override;
	virtual bool Evaluate(FPoseContext& Output) override;

private:
	void Bend(FCompactPose& Pose) const;
	void HoldGun(FCompactPose& Pose, const FCompactPose& Aim) const;

	FTBSPose Pose;
	TArray<float> Mask;
	TArray<FCompactPoseBoneIndex> Spine;
	/** Left upper arm, forearm and hand, then the right hand. */
	TArray<FCompactPoseBoneIndex> Arms;
	uint16 Serial = 0;
};

/** Let a body fall under its own weight. The death clips are only the start of a fall and end on the feet. */
void TBSCollapse(USkeletalMeshComponent* Body, const FVector& Push);

/** Plays clips straight from code: the same rules as the browser game, with no animation graph to keep in step. */
UCLASS(Transient)
class UTBSAnim : public UAnimInstance
{
	GENERATED_BODY()

public:
	FTBSPose Pose;

protected:
	virtual FAnimInstanceProxy* CreateAnimInstanceProxy() override { return new FTBSAnimProxy(this); }
	virtual void DestroyAnimInstanceProxy(FAnimInstanceProxy* Proxy) override { delete Proxy; }
};
