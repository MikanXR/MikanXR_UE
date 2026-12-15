#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "MikanRecordableAvatarComponent.generated.h"

struct FMikanAvatarModelRead;

UENUM(BlueprintType)
enum class EMikanAvatarModelState : uint8
{
	// No model file is known: the avatar records with no model
	None,
	// The model file is being read and hashed, and the avatar waits for it
	Reading,
	// The hash is known and the avatar records under it
	Ready,
	// The file could not be read: the avatar records with no model
	Failed
};

// Marks a character for the Mikan client's avatar recorder. Add it to the actor that owns the
// character's skeletal mesh. While the Mikan editor records a take, every enabled one is written
// into it: the model file's nodes as joints, named as the file names them, and the mesh's morph
// targets.
//
// The model file is what an offline renderer rebuilds the avatar from, so it travels with the
// take, named by its SHA-256. For a mesh VRM4U imported the path is found in the asset, and
// ModelFilePath overrides it. Without a file the poses still record, as the mesh's own bones
// under Unreal's names, but a renderer has no model to put them on.
UCLASS(ClassGroup = (Mikan), BlueprintType, Blueprintable, meta = (BlueprintSpawnableComponent))
class MIKANXR_API UMikanRecordableAvatarComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UMikanRecordableAvatarComponent(const FObjectInitializer& ObjectInitializer);

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	// The mesh that is recorded. Unset takes the owner's first skeletal mesh component that
	// has a mesh.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Mikan")
	TObjectPtr<class USkeletalMeshComponent> SkeletalMeshComponent;

	// The absolute path of the model file the mesh was imported from. Empty takes the path
	// VRM4U kept in the mesh asset.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Mikan")
	FString ModelFilePath;

	// The avatar's name in a recording. Empty takes the owner's name.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Mikan")
	FString AvatarName;

	// Off keeps this avatar out of recordings without removing the component
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Mikan")
	bool bRecordingEnabled = true;

	// Reads the mesh and the model file again. Call it after changing SkeletalMeshComponent or
	// ModelFilePath while playing.
	UFUNCTION(BlueprintCallable, Category = "Mikan")
	void RefreshAvatar();

	UFUNCTION(BlueprintPure, Category = "Mikan")
	EMikanAvatarModelState GetModelState() const { return ModelState; }

	// Lowercase hex, and empty unless the state is Ready
	UFUNCTION(BlueprintPure, Category = "Mikan")
	const FString& GetModelSha256() const { return ModelSha256; }

	// The model file in use, from the override or from the mesh asset. Empty when there is none.
	UFUNCTION(BlueprintPure, Category = "Mikan")
	const FString& GetResolvedModelFilePath() const { return ResolvedModelFilePath; }

	FString GetResolvedAvatarName() const;
	class USkeletalMeshComponent* GetResolvedMeshComponent() const { return ResolvedMeshComponent; }
	bool IsModelPathFromMeshAsset() const { return bModelPathFromMeshAsset; }
	// 0 or 1 for a VRM file, INDEX_NONE otherwise
	int32 GetModelVrmMajorVersion() const;

	// The joints and morph targets, which fix the layout of every sampled pose. Built on first
	// use once the model state has settled, and again when the mesh or the pose source changes.
	// Returns false while there is nothing to record: no mesh, or a model still being read.
	bool RefreshStructureIfChanged();

	// Counts up each time the joints or the morph targets change, which the recorder reads as
	// another avatar
	int32 GetStructureVersion() const { return StructureVersion; }
	const TArray<FString>& GetJointNames() const { return JointNames; }
	const TArray<int32>& GetJointParents() const { return JointParents; }
	// Seven floats per joint
	const TArray<float>& GetRestPose() const { return RestPose; }
	const TArray<FString>& GetMorphTargetNames() const { return MorphTargetNames; }
	// The joints the model file names that the mesh has no bone for, which stay at rest
	int32 GetUnmappedJointCount() const { return UnmappedJointCount; }
	// The scale VRM4U imported the model with
	double GetModelScale() const { return ModelScale; }
	// How far the mesh's reference pose, read back through the import map, sits from the model
	// file's rest pose at the worst joint. Both stay near zero while the import map holds.
	double GetRestTranslationErrorMeters() const { return RestTranslationErrorMeters; }
	double GetRestRotationErrorDegrees() const { return RestRotationErrorDegrees; }

	// Fills the joint poses and morph weights from the mesh as it stands, laid out as the
	// structure is. Returns false when the structure is not built.
	bool SamplePose(TArray<float>& OutJointPoses, TArray<float>& OutMorphWeights) const;

	// "<joint index> <bone index> <reference pose in component space>" per joint, for checking
	// the import map from outside
	void DescribeJoints(TArray<FString>& OutLines) const;

protected:
	void ResolveMeshComponent();
	FString FindModelFilePath(bool& bOutFromMeshAsset) const;
	void BeginModelRead();
	void EndModelRead(const TSharedPtr<const FMikanAvatarModelRead>& Read);
	class USkinnedMeshComponent* FindPoseSource() const;
	void BuildStructure();

	UPROPERTY(Transient)
	TObjectPtr<class AMikanClient> OwnerMikanClient;

	UPROPERTY(Transient)
	TObjectPtr<class USkeletalMeshComponent> ResolvedMeshComponent;

	FString ResolvedModelFilePath;
	bool bModelPathFromMeshAsset = false;
	EMikanAvatarModelState ModelState = EMikanAvatarModelState::None;
	FString ModelSha256;
	// The finished read of the model file, shared with every component of the same file
	TSharedPtr<const FMikanAvatarModelRead> ModelRead;
	// Counts up with each read begun, so a read that finishes after a later one began is dropped
	int32 ModelReadSerial = 0;

	bool bStructureBuilt = false;
	int32 StructureVersion = 0;
	// What the structure was built from
	TWeakObjectPtr<class USkeletalMesh> StructureMesh;
	TWeakObjectPtr<class USkinnedMeshComponent> StructurePoseSource;
	TWeakObjectPtr<class USkeletalMesh> StructurePoseSourceMesh;

	TArray<FString> JointNames;
	TArray<int32> JointParents;
	TArray<float> RestPose;
	// Each joint's bone in the pose source's reference skeleton, INDEX_NONE for a joint the mesh
	// has no bone for
	TArray<int32> JointBoneIndices;
	TArray<FString> MorphTargetNames;
	int32 UnmappedJointCount = 0;
	double ModelScale = 1.0;
	double RestTranslationErrorMeters = 0.0;
	double RestRotationErrorDegrees = 0.0;
};
