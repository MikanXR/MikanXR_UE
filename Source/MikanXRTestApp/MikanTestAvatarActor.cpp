#include "MikanTestAvatarActor.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "MikanRecordableAvatarComponent.h"

void FMikanTestAvatarAnimInstanceProxy::PreUpdate(UAnimInstance* InAnimInstance, float DeltaSeconds)
{
	Super::PreUpdate(InAnimInstance, DeltaSeconds);

	const AMikanTestAvatarActor* Avatar = Cast<AMikanTestAvatarActor>(InAnimInstance->GetOwningActor());
	const UWorld* World = InAnimInstance->GetWorld();
	if (Avatar && World)
	{
		BoneSways = Avatar->BoneSways;
		TimeSeconds = World->GetTimeSeconds();
	}
}

bool FMikanTestAvatarAnimInstanceProxy::Evaluate(FPoseContext& Output)
{
	Output.ResetToRefPose();

	const FBoneContainer& BoneContainer = Output.Pose.GetBoneContainer();
	for (const FMikanTestBoneSway& Sway : BoneSways)
	{
		const int32 MeshBoneIndex = BoneContainer.GetPoseBoneIndexForBoneName(Sway.BoneName);
		const FCompactPoseBoneIndex BoneIndex =
			MeshBoneIndex != INDEX_NONE ? BoneContainer.MakeCompactPoseIndex(FMeshPoseBoneIndex(MeshBoneIndex)) : FCompactPoseBoneIndex(INDEX_NONE);
		if (!BoneIndex.IsValid() || Sway.PeriodSeconds <= 0.f)
		{
			continue;
		}

		const float Phase = FMath::Sin(UE_TWO_PI * TimeSeconds / Sway.PeriodSeconds);
		const FQuat Swing(Sway.Axis.GetSafeNormal(), FMath::DegreesToRadians(Sway.OffsetDegrees + Sway.Degrees * Phase));

		// The swing comes after the bone's own rotation, so its axis is the parent bone's
		FTransform& BoneTransform = Output.Pose[BoneIndex];
		BoneTransform.SetRotation((Swing * BoneTransform.GetRotation()).GetNormalized());
	}

	return true;
}

FAnimInstanceProxy* UMikanTestAvatarAnimInstance::CreateAnimInstanceProxy()
{
	return new FMikanTestAvatarAnimInstanceProxy(this);
}

AMikanTestAvatarActor::AMikanTestAvatarActor()
{
	PrimaryActorTick.bCanEverTick = true;

	Mesh = CreateDefaultSubobject<USkeletalMeshComponent>(TEXT("Mesh"));
	// The level viewport may look elsewhere while a Mikan camera captures the character
	Mesh->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
	RootComponent = Mesh;

	RecordableAvatar = CreateDefaultSubobject<UMikanRecordableAvatarComponent>(TEXT("RecordableAvatar"));
}

void AMikanTestAvatarActor::BeginPlay()
{
	Mesh->SetAnimInstanceClass(UMikanTestAvatarAnimInstance::StaticClass());

	Super::BeginPlay();
}

void AMikanTestAvatarActor::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	if (MorphTargetNames.IsEmpty() || MorphPeriodSeconds <= 0.f)
	{
		return;
	}

	// One morph target at a time, each over one period
	const float Turns = GetWorld()->GetTimeSeconds() / MorphPeriodSeconds;
	const int32 ActiveIndex = FMath::FloorToInt32(Turns) % MorphTargetNames.Num();
	const float Weight = 0.5f - 0.5f * FMath::Cos(UE_TWO_PI * FMath::Frac(Turns));
	for (int32 MorphIndex = 0; MorphIndex < MorphTargetNames.Num(); ++MorphIndex)
	{
		Mesh->SetMorphTarget(MorphTargetNames[MorphIndex], MorphIndex == ActiveIndex ? Weight : 0.f);
	}
}
