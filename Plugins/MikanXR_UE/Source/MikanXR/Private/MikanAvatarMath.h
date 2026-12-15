#pragma once

#include "CoreMinimal.h"
#include "MikanMathTypes.h"

// One node of a glTF model file
struct FMikanAvatarModelNode
{
	FString Name;
	// Index into the file's node list, INDEX_NONE for a root
	int32 ParentIndex = INDEX_NONE;
	// The node's transform under its parent in the file's own space, as a row vector matrix
	FMatrix LocalMatrix = FMatrix::Identity;
};

// What an avatar's model file says about its skeleton and morph targets
struct FMikanAvatarModel
{
	// In file order
	TArray<FMikanAvatarModelNode> Nodes;
	// The morph target names of every mesh, in the order they are first met
	TArray<FString> MorphTargetNames;
	// The node of the VRM humanoid's hips, INDEX_NONE when the file names none
	int32 HipsNodeIndex = INDEX_NONE;
	// 0 for VRM 0.x, 1 for VRM 1.0, INDEX_NONE for a glTF file that is not a VRM
	int32 VrmMajorVersion = INDEX_NONE;
};

// A joint's pose in avatar model space, relative to the avatar's root and not to its parent
struct FMikanAvatarJointPose
{
	FQuat Rotation = FQuat::Identity;
	FVector Translation = FVector::ZeroVector;
};

// The numbers a recorded avatar is made of, with no engine object involved.
//
// Avatar model space is right handed with +Y up, in meters. It is the space of a VRM 0.x file,
// and the space of a VRM 1.0 file turned half about +Y, so an avatar of either version faces -Z
// at rest. A joint is seven floats: the rotation quaternion (x, y, z, w) then the translation,
// with scale dropped.
//
// VRM4U imports model space into a skeletal mesh's component space as
// (X, Y, Z) cm = 100 * ModelScale * (-x, -z, y), which mirrors: component space is left handed.
namespace MikanAvatarMath
{
	constexpr int32 kFloatsPerJoint = 7;

	// Finds the JSON text of a glTF file: the first chunk of a binary file, or the whole of a
	// text one
	bool ExtractGltfJson(TConstArrayView64<uint8> FileBytes, FString& OutJson, FString& OutError);

	// Reads the nodes, the morph target names and the VRM humanoid out of a glTF file's JSON
	bool ParseGltfModel(const FString& Json, FMikanAvatarModel& OutModel, FString& OutError);

	// The file's nodes ordered so a parent comes before its children: depth first from each root,
	// in file order. OutNodeOrder holds file node indices, and OutParents each entry's parent as
	// an index into the same order, INDEX_NONE for a root.
	void OrderNodesParentsFirst(const FMikanAvatarModel& Model, TArray<int32>& OutNodeOrder, TArray<int32>& OutParents);

	// Each node's rest pose in model space, by file node index, composed down the hierarchy
	void ComposeRestPoses(const FMikanAvatarModel& Model, TArray<FMikanAvatarJointPose>& OutRestPoses);

	// VRM4U's rule for bones that share a name: in order, the first keeps its name and the Nth
	// from the second on takes "<name>_<NN>"
	void MakeDuplicateSuffixedNames(const TArray<FString>& Names, TArray<FString>& OutNames);

	// A pose in a VRM4U mesh's component space as a pose in model space
	FVector ComponentToModelTranslation(const FVector& ComponentTranslation, double ModelScale);
	FQuat ComponentToModelRotation(const FQuat& ComponentRotation);
	FMikanAvatarJointPose ComponentToModelPose(const FTransform& ComponentPose, double ModelScale);

	void WriteJoint(const FMikanAvatarJointPose& Pose, float* OutJointFloats);

	// What carries model space into the stage space of a camera. ComponentInStage is the mesh
	// component's transform relative to the stage, already in Mikan's axes and meters, and the
	// import map goes in front of it: seen from Mikan's axes it is a half turn about +Y and a
	// scale of 100 * ModelScale / MetersToUU.
	MikanMatrix4f ComposeRootTransform(const MikanTransform& ComponentInStage, double ModelScale, double MetersToUU);
}
