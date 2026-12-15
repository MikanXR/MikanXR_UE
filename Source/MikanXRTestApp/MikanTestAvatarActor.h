#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimInstanceProxy.h"
#include "GameFramework/Actor.h"
#include "MikanTestAvatarActor.generated.h"

// One bone swung back and forth about an axis of its parent bone
USTRUCT(BlueprintType)
struct FMikanTestBoneSway
{
	GENERATED_BODY()

	// The bone's name in the skeletal mesh, which is the name VRM4U gave it on import
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Mikan Test")
	FName BoneName;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Mikan Test")
	FVector Axis = FVector::UpVector;

	// The swing to each side of the offset
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Mikan Test")
	float Degrees = 20.f;

	// The angle the swing is centered on
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Mikan Test")
	float OffsetDegrees = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Mikan Test")
	float PeriodSeconds = 2.f;
};

// Poses the mesh on a worker thread: the reference pose with each sway applied
USTRUCT()
struct FMikanTestAvatarAnimInstanceProxy : public FAnimInstanceProxy
{
	GENERATED_BODY()

	FMikanTestAvatarAnimInstanceProxy() = default;
	FMikanTestAvatarAnimInstanceProxy(UAnimInstance* Instance) : FAnimInstanceProxy(Instance) {}

	virtual void PreUpdate(UAnimInstance* InAnimInstance, float DeltaSeconds) override;
	virtual bool Evaluate(FPoseContext& Output) override;

	TArray<FMikanTestBoneSway> BoneSways;
	float TimeSeconds = 0.f;
};

// The animation instance AMikanTestAvatarActor gives its mesh. It needs no animation asset.
UCLASS(Transient, NotBlueprintable)
class UMikanTestAvatarAnimInstance : public UAnimInstance
{
	GENERATED_BODY()

protected:
	virtual FAnimInstanceProxy* CreateAnimInstanceProxy() override;
};

// The test project's demo character for avatar recording: a skeletal mesh with a
// MikanRecordableAvatarComponent that moves by itself, so a take recorded in the Mikan editor
// holds poses and morph weights that change. It sways the listed bones and opens and closes
// the listed morph targets while the level plays.
UCLASS()
class AMikanTestAvatarActor : public AActor
{
	GENERATED_BODY()

public:
	AMikanTestAvatarActor();

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Mikan Test")
	TObjectPtr<class USkeletalMeshComponent> Mesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Mikan Test")
	TObjectPtr<class UMikanRecordableAvatarComponent> RecordableAvatar;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Mikan Test")
	TArray<FMikanTestBoneSway> BoneSways;

	// Each of these morph targets runs from 0 to 1 and back, one after another
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Mikan Test")
	TArray<FName> MorphTargetNames;

	// How long one morph target takes to open and close
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Mikan Test")
	float MorphPeriodSeconds = 1.f;
};
