#include "MikanRecordableAvatarComponent.h"
#include "MikanAvatarMath.h"
#include "MikanClient.h"
#include "IMikanXRModule.h"
#include "Animation/MorphTarget.h"
#include "Async/Async.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/AssetUserData.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "InterchangeHelper.h"
#include "IPlatformCrypto.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "PlatformCryptoTypes.h"
#include "ReferenceSkeleton.h"

// What one read of a model file found. Made on a worker thread, then only read.
struct FMikanAvatarModelRead
{
	FDateTime FileTimeStamp;
	int64 FileSize = 0;

	// The file was read and hashed
	bool bHashed = false;
	FString Sha256;
	FString HashError;

	// Its glTF JSON was understood
	bool bHasModel = false;
	FMikanAvatarModel Model;
	FString ModelError;
};

namespace
{
	constexpr int64 kHashBlockBytes = 1 << 20;

	// The finished read of each model file by its path, so a file is read and hashed once and
	// not again by every character that uses it or by every play session. A file whose time
	// stamp or size has changed is read again. Game thread only.
	TMap<FString, TSharedPtr<const FMikanAvatarModelRead>> GModelReadsByPath;

	TSharedRef<FMikanAvatarModelRead> ReadModelFile(const FString& Path, FEncryptionContext& CryptoContext)
	{
		TSharedRef<FMikanAvatarModelRead> Read = MakeShared<FMikanAvatarModelRead>();

		TArray64<uint8> FileBytes;
		if (!FFileHelper::LoadFileToArray(FileBytes, *Path))
		{
			Read->HashError = TEXT("the file could not be read");
			return Read;
		}

		FSHA256Hasher Hasher = CryptoContext.CreateSHA256Hasher();
		bool bHashOk = true;
		for (int64 Offset = 0; bHashOk && Offset < FileBytes.Num(); Offset += kHashBlockBytes)
		{
			const int32 BlockBytes = (int32)FMath::Min(kHashBlockBytes, FileBytes.Num() - Offset);
			bHashOk = Hasher.Update(TArrayView<const uint8>(FileBytes.GetData() + Offset, BlockBytes)) == EPlatformCryptoResult::Success;
		}

		uint8 Digest[FSHA256Hasher::OutputByteLength];
		bHashOk = bHashOk && Hasher.Finalize(TArrayView<uint8>(Digest, FSHA256Hasher::OutputByteLength)) == EPlatformCryptoResult::Success;
		if (!bHashOk)
		{
			Read->HashError = TEXT("the SHA-256 could not be computed");
			return Read;
		}

		Read->bHashed = true;
		Read->Sha256 = BytesToHexLower(Digest, FSHA256Hasher::OutputByteLength);

		FString Json;
		Read->bHasModel = MikanAvatarMath::ExtractGltfJson(FileBytes, Json, Read->ModelError)
			&& MikanAvatarMath::ParseGltfModel(Json, Read->Model, Read->ModelError);

		return Read;
	}

	// VRM4U keeps the path of the file a mesh was imported from in the mesh's asset user data.
	// The classes are found by name and read through reflection, so the plugin loads and builds
	// without VRM4U.
	FString FindVrm4uSourceFilePath(const USkeletalMesh* Mesh)
	{
		const TArray<UAssetUserData*>* UserDataArray = Mesh ? Mesh->GetAssetUserDataArray() : nullptr;
		if (!UserDataArray)
		{
			return FString();
		}

		for (const UAssetUserData* UserData : *UserDataArray)
		{
			bool bIsVrmUserData = false;
			for (const UClass* Class = UserData ? UserData->GetClass() : nullptr; Class && !bIsVrmUserData; Class = Class->GetSuperClass())
			{
				bIsVrmUserData = Class->GetName() == TEXT("VrmAssetUserData");
			}
			if (!bIsVrmUserData)
			{
				continue;
			}

			const FObjectPropertyBase* AssetListProperty =
				FindFProperty<FObjectPropertyBase>(UserData->GetClass(), TEXT("VrmAssetListObject"));
			const UObject* AssetList = AssetListProperty ? AssetListProperty->GetObjectPropertyValue_InContainer(UserData) : nullptr;
			const FStrProperty* PathProperty =
				AssetList ? FindFProperty<FStrProperty>(AssetList->GetClass(), TEXT("FileFullPathName")) : nullptr;
			if (PathProperty)
			{
				return PathProperty->GetPropertyValue_InContainer(AssetList);
			}
		}

		return FString();
	}

	// The engine's rule for an imported name, which VRM4U names bones and morph targets by
	FString MakeUnrealName(const FString& FileName, bool bIsJoint)
	{
		FString Name = FileName;
		UE::Interchange::SanitizeName(Name, bIsJoint);

		return Name;
	}

	// Every raw bone's reference pose in component space
	void ComposeReferencePose(const FReferenceSkeleton& RefSkeleton, TArray<FTransform>& OutComponentPoses)
	{
		const TArray<FTransform>& LocalPoses = RefSkeleton.GetRawRefBonePose();
		const int32 BoneCount = RefSkeleton.GetRawBoneNum();

		OutComponentPoses.SetNum(BoneCount);
		for (int32 BoneIndex = 0; BoneIndex < BoneCount; ++BoneIndex)
		{
			const int32 ParentIndex = RefSkeleton.GetRawParentIndex(BoneIndex);
			OutComponentPoses[BoneIndex] =
				ParentIndex != INDEX_NONE ? LocalPoses[BoneIndex] * OutComponentPoses[ParentIndex] : LocalPoses[BoneIndex];
		}
	}
}

UMikanRecordableAvatarComponent::UMikanRecordableAvatarComponent(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{}

void UMikanRecordableAvatarComponent::BeginPlay()
{
	Super::BeginPlay();

	RefreshAvatar();

	OwnerMikanClient = Cast<AMikanClient>(UGameplayStatics::GetActorOfClass(this, AMikanClient::StaticClass()));
	if (OwnerMikanClient)
	{
		OwnerMikanClient->RegisterMikanAvatar(this);
	}
	else
	{
		UE_LOG(MikanXRLog, Warning,
			TEXT("MikanRecordableAvatarComponent: no MikanClient actor in the level, so %s is not recorded"),
			*GetResolvedAvatarName());
	}
}

void UMikanRecordableAvatarComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (OwnerMikanClient)
	{
		OwnerMikanClient->UnregisterMikanAvatar(this);
		OwnerMikanClient = nullptr;
	}

	// A read in flight is dropped
	++ModelReadSerial;

	Super::EndPlay(EndPlayReason);
}

void UMikanRecordableAvatarComponent::RefreshAvatar()
{
	ResolveMeshComponent();
	BeginModelRead();

	bStructureBuilt = false;
}

FString UMikanRecordableAvatarComponent::GetResolvedAvatarName() const
{
	if (!AvatarName.IsEmpty())
	{
		return AvatarName;
	}

	const AActor* Owner = GetOwner();
	return Owner ? Owner->GetName() : GetName();
}

int32 UMikanRecordableAvatarComponent::GetModelVrmMajorVersion() const
{
	return ModelRead.IsValid() && ModelRead->bHasModel ? ModelRead->Model.VrmMajorVersion : INDEX_NONE;
}

void UMikanRecordableAvatarComponent::ResolveMeshComponent()
{
	ResolvedMeshComponent = SkeletalMeshComponent;
	if (ResolvedMeshComponent || !GetOwner())
	{
		return;
	}

	TInlineComponentArray<USkeletalMeshComponent*> MeshComponents(GetOwner());
	for (USkeletalMeshComponent* MeshComponent : MeshComponents)
	{
		if (MeshComponent->GetSkeletalMeshAsset())
		{
			ResolvedMeshComponent = MeshComponent;
			return;
		}
	}
}

FString UMikanRecordableAvatarComponent::FindModelFilePath(bool& bOutFromMeshAsset) const
{
	bOutFromMeshAsset = false;

	FString Path = ModelFilePath;
	if (Path.IsEmpty() && ResolvedMeshComponent)
	{
		Path = FindVrm4uSourceFilePath(ResolvedMeshComponent->GetSkeletalMeshAsset());
		bOutFromMeshAsset = !Path.IsEmpty();
	}
	if (Path.IsEmpty())
	{
		return Path;
	}

	FPaths::NormalizeFilename(Path);
	if (FPaths::IsRelative(Path))
	{
		Path = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir(), Path);
	}

	return Path;
}

void UMikanRecordableAvatarComponent::BeginModelRead()
{
	++ModelReadSerial;
	ModelSha256.Reset();
	ModelRead.Reset();

	ResolvedModelFilePath = FindModelFilePath(bModelPathFromMeshAsset);
	if (ResolvedModelFilePath.IsEmpty())
	{
		ModelState = EMikanAvatarModelState::None;
		return;
	}

	const FFileStatData FileStat = IFileManager::Get().GetStatData(*ResolvedModelFilePath);
	if (!FileStat.bIsValid || FileStat.bIsDirectory)
	{
		ModelState = EMikanAvatarModelState::Failed;
		UE_LOG(MikanXRLog, Warning,
			TEXT("MikanRecordableAvatarComponent: %s names no file, so %s records with no model"),
			*ResolvedModelFilePath, *GetResolvedAvatarName());
		return;
	}

	const TSharedPtr<const FMikanAvatarModelRead>* CachedRead = GModelReadsByPath.Find(ResolvedModelFilePath);
	if (CachedRead && (*CachedRead)->FileTimeStamp == FileStat.ModificationTime && (*CachedRead)->FileSize == FileStat.FileSize)
	{
		EndModelRead(*CachedRead);
		return;
	}

	ModelState = EMikanAvatarModelState::Reading;

	// The file is read and hashed on a worker thread, since a model runs to tens of megabytes
	AsyncTask(ENamedThreads::AnyBackgroundThreadNormalTask,
		[WeakThis = TWeakObjectPtr<UMikanRecordableAvatarComponent>(this),
		 Serial = ModelReadSerial,
		 Path = ResolvedModelFilePath,
		 FileStat,
		 CryptoContext = IPlatformCrypto::Get().CreateContext()]() mutable
		{
			const TSharedRef<FMikanAvatarModelRead> Read = ReadModelFile(Path, *CryptoContext);
			Read->FileTimeStamp = FileStat.ModificationTime;
			Read->FileSize = FileStat.FileSize;

			AsyncTask(ENamedThreads::GameThread,
				[WeakThis, Serial, Path, Read]()
				{
					if (Read->bHashed)
					{
						GModelReadsByPath.Add(Path, Read);
					}

					UMikanRecordableAvatarComponent* Self = WeakThis.Get();
					if (Self && Self->ModelReadSerial == Serial)
					{
						Self->EndModelRead(Read);
					}
				});
		});
}

void UMikanRecordableAvatarComponent::EndModelRead(const TSharedPtr<const FMikanAvatarModelRead>& Read)
{
	bStructureBuilt = false;

	if (!Read->bHashed)
	{
		ModelState = EMikanAvatarModelState::Failed;
		UE_LOG(MikanXRLog, Warning,
			TEXT("MikanRecordableAvatarComponent: reading %s failed (%s), so %s records with no model"),
			*ResolvedModelFilePath, *Read->HashError, *GetResolvedAvatarName());
		return;
	}

	ModelRead = Read;
	ModelSha256 = Read->Sha256;
	ModelState = EMikanAvatarModelState::Ready;

	UE_LOG(MikanXRLog, Log,
		TEXT("MikanRecordableAvatarComponent: %s has the model %s (%lld bytes from %s)"),
		*GetResolvedAvatarName(), *ModelSha256, Read->FileSize, *ResolvedModelFilePath);

	if (!Read->bHasModel)
	{
		UE_LOG(MikanXRLog, Warning,
			TEXT("MikanRecordableAvatarComponent: %s is not understood as glTF (%s), so %s records the mesh's own bones under Unreal's names"),
			*ResolvedModelFilePath, *Read->ModelError, *GetResolvedAvatarName());
	}
}

USkinnedMeshComponent* UMikanRecordableAvatarComponent::FindPoseSource() const
{
	if (!ResolvedMeshComponent)
	{
		return nullptr;
	}

	// A mesh that follows a leader is drawn with the leader's bones
	USkinnedMeshComponent* Leader = ResolvedMeshComponent->LeaderPoseComponent.Get();
	return Leader ? Leader : ResolvedMeshComponent.Get();
}

bool UMikanRecordableAvatarComponent::RefreshStructureIfChanged()
{
	if (!ResolvedMeshComponent || ModelState == EMikanAvatarModelState::Reading)
	{
		return false;
	}

	const USkinnedMeshComponent* PoseSource = FindPoseSource();
	const USkeletalMesh* Mesh = ResolvedMeshComponent->GetSkeletalMeshAsset();
	const USkeletalMesh* PoseSourceMesh = PoseSource ? Cast<USkeletalMesh>(PoseSource->GetSkinnedAsset()) : nullptr;
	if (!Mesh || !PoseSourceMesh)
	{
		return false;
	}

	if (!bStructureBuilt || StructureMesh.Get() != Mesh || StructurePoseSource.Get() != PoseSource || StructurePoseSourceMesh.Get() != PoseSourceMesh)
	{
		BuildStructure();
	}

	return bStructureBuilt;
}

void UMikanRecordableAvatarComponent::BuildStructure()
{
	USkinnedMeshComponent* PoseSource = FindPoseSource();
	USkeletalMesh* Mesh = ResolvedMeshComponent->GetSkeletalMeshAsset();
	USkeletalMesh* PoseSourceMesh = Cast<USkeletalMesh>(PoseSource->GetSkinnedAsset());

	StructureMesh = Mesh;
	StructurePoseSource = PoseSource;
	StructurePoseSourceMesh = PoseSourceMesh;

	const FReferenceSkeleton& RefSkeleton = PoseSourceMesh->GetRefSkeleton();
	TArray<FTransform> ReferencePoses;
	ComposeReferencePose(RefSkeleton, ReferencePoses);

	JointNames.Reset();
	JointParents.Reset();
	JointBoneIndices.Reset();
	RestPose.Reset();
	UnmappedJointCount = 0;
	ModelScale = 1.0;
	RestTranslationErrorMeters = 0.0;
	RestRotationErrorDegrees = 0.0;

	const FMikanAvatarModel* Model = ModelRead.IsValid() && ModelRead->bHasModel ? &ModelRead->Model : nullptr;
	if (Model && Model->Nodes.Num() > 0)
	{
		// The joints are the file's nodes under the file's names, so a reader finds each in the
		// model by name, and their rest pose is the file's own
		TArray<int32> NodeOrder;
		TArray<FMikanAvatarJointPose> NodeRestPoses;
		MikanAvatarMath::OrderNodesParentsFirst(*Model, NodeOrder, JointParents);
		MikanAvatarMath::ComposeRestPoses(*Model, NodeRestPoses);

		const int32 JointCount = NodeOrder.Num();

		// VRM4U renames each node through the engine's rule for bone names, then tells apart
		// the bones that end up sharing a name
		TArray<FString> BoneNames;
		TArray<FString> SuffixedBoneNames;
		for (int32 NodeIndex : NodeOrder)
		{
			JointNames.Add(Model->Nodes[NodeIndex].Name);
			BoneNames.Add(MakeUnrealName(Model->Nodes[NodeIndex].Name, true));
		}
		MikanAvatarMath::MakeDuplicateSuffixedNames(BoneNames, SuffixedBoneNames);

		TSet<int32> ClaimedBones;
		JointBoneIndices.Init(INDEX_NONE, JointCount);
		for (int32 JointIndex = 0; JointIndex < JointCount; ++JointIndex)
		{
			int32 BoneIndex = RefSkeleton.FindRawBoneIndex(FName(*SuffixedBoneNames[JointIndex]));
			if (BoneIndex == INDEX_NONE || ClaimedBones.Contains(BoneIndex))
			{
				BoneIndex = RefSkeleton.FindRawBoneIndex(FName(*BoneNames[JointIndex]));
			}

			if (BoneIndex != INDEX_NONE && !ClaimedBones.Contains(BoneIndex))
			{
				ClaimedBones.Add(BoneIndex);
				JointBoneIndices[JointIndex] = BoneIndex;
			}
			else
			{
				++UnmappedJointCount;
			}
		}

		// VRM4U's import scale is not kept in the asset. It is how far the mesh's reference
		// pose sits from the origin against the file's rest, read at the hips when the file
		// names them and otherwise at the joint farthest from the origin.
		int32 ScaleJointIndex = INDEX_NONE;
		double ScaleJointDistance = UE_KINDA_SMALL_NUMBER;
		for (int32 JointIndex = 0; JointIndex < JointCount; ++JointIndex)
		{
			if (JointBoneIndices[JointIndex] == INDEX_NONE)
			{
				continue;
			}

			const double Distance = NodeRestPoses[NodeOrder[JointIndex]].Translation.Size();
			if (NodeOrder[JointIndex] == Model->HipsNodeIndex && Distance > UE_KINDA_SMALL_NUMBER)
			{
				ScaleJointIndex = JointIndex;
				ScaleJointDistance = Distance;
				break;
			}
			if (Distance > ScaleJointDistance)
			{
				ScaleJointIndex = JointIndex;
				ScaleJointDistance = Distance;
			}
		}
		if (ScaleJointIndex != INDEX_NONE)
		{
			const double ReferenceDistance = ReferencePoses[JointBoneIndices[ScaleJointIndex]].GetLocation().Size();
			if (ReferenceDistance > UE_KINDA_SMALL_NUMBER)
			{
				ModelScale = ReferenceDistance / (100.0 * ScaleJointDistance);
			}
		}

		RestPose.SetNumZeroed(MikanAvatarMath::kFloatsPerJoint * JointCount);
		for (int32 JointIndex = 0; JointIndex < JointCount; ++JointIndex)
		{
			const FMikanAvatarJointPose& NodeRestPose = NodeRestPoses[NodeOrder[JointIndex]];
			MikanAvatarMath::WriteJoint(NodeRestPose, &RestPose[JointIndex * MikanAvatarMath::kFloatsPerJoint]);

			const int32 BoneIndex = JointBoneIndices[JointIndex];
			if (BoneIndex != INDEX_NONE)
			{
				const FMikanAvatarJointPose ReferencePose = MikanAvatarMath::ComponentToModelPose(ReferencePoses[BoneIndex], ModelScale);
				RestTranslationErrorMeters = FMath::Max(
					RestTranslationErrorMeters, FVector::Dist(ReferencePose.Translation, NodeRestPose.Translation));
				RestRotationErrorDegrees = FMath::Max(
					RestRotationErrorDegrees, FMath::RadiansToDegrees(ReferencePose.Rotation.AngularDistance(NodeRestPose.Rotation)));
			}
		}
	}
	else
	{
		// With no model file to follow, the joints are the mesh's own bones
		const int32 JointCount = RefSkeleton.GetRawBoneNum();

		RestPose.SetNumZeroed(MikanAvatarMath::kFloatsPerJoint * JointCount);
		for (int32 BoneIndex = 0; BoneIndex < JointCount; ++BoneIndex)
		{
			JointNames.Add(RefSkeleton.GetBoneName(BoneIndex).ToString());
			JointParents.Add(RefSkeleton.GetRawParentIndex(BoneIndex));
			JointBoneIndices.Add(BoneIndex);
			MikanAvatarMath::WriteJoint(
				MikanAvatarMath::ComponentToModelPose(ReferencePoses[BoneIndex], ModelScale),
				&RestPose[BoneIndex * MikanAvatarMath::kFloatsPerJoint]);
		}
	}

	// One morph target per morph target of the mesh, in the mesh's order, under the file's name
	// for it. VRM4U keeps a target's name unless the name holds a character an object name
	// cannot.
	TMap<FString, FString> FileMorphNamesByUnrealName;
	if (Model)
	{
		for (const FString& FileMorphName : Model->MorphTargetNames)
		{
			FileMorphNamesByUnrealName.FindOrAdd(MakeUnrealName(FileMorphName, false), FileMorphName);
		}
		for (const FString& FileMorphName : Model->MorphTargetNames)
		{
			FileMorphNamesByUnrealName.Add(FileMorphName, FileMorphName);
		}
	}

	MorphTargetNames.Reset();
	for (const UMorphTarget* MorphTarget : Mesh->GetMorphTargets())
	{
		const FString UnrealName = MorphTarget ? MorphTarget->GetName() : FString();
		const FString* FileMorphName = FileMorphNamesByUnrealName.Find(UnrealName);
		MorphTargetNames.Add(FileMorphName ? *FileMorphName : UnrealName);
	}

	bStructureBuilt = true;
	++StructureVersion;

	if (Model)
	{
		UE_LOG(MikanXRLog, Log,
			TEXT("MikanRecordableAvatarComponent: %s records %d joints from its model file, %d of them with no bone in %s, and %d morph targets. ")
			TEXT("Import scale %g, and the reference pose sits within %.4f mm and %.3f degrees of the file's rest."),
			*GetResolvedAvatarName(), JointNames.Num(), UnmappedJointCount, *PoseSourceMesh->GetName(), MorphTargetNames.Num(),
			ModelScale, RestTranslationErrorMeters * 1000.0, RestRotationErrorDegrees);
	}
	else
	{
		UE_LOG(MikanXRLog, Log,
			TEXT("MikanRecordableAvatarComponent: %s records the %d bones of %s under Unreal's names and %d morph targets"),
			*GetResolvedAvatarName(), JointNames.Num(), *PoseSourceMesh->GetName(), MorphTargetNames.Num());
	}
}

bool UMikanRecordableAvatarComponent::SamplePose(TArray<float>& OutJointPoses, TArray<float>& OutMorphWeights) const
{
	const USkinnedMeshComponent* PoseSource = StructurePoseSource.Get();
	if (!bStructureBuilt || !PoseSource || !ResolvedMeshComponent)
	{
		return false;
	}

	// A joint with no bone, or a mesh that has not been posed yet, stays at rest
	OutJointPoses = RestPose;

	const TArray<FTransform>& ComponentPoses = PoseSource->GetComponentSpaceTransforms();
	for (int32 JointIndex = 0; JointIndex < JointBoneIndices.Num(); ++JointIndex)
	{
		const int32 BoneIndex = JointBoneIndices[JointIndex];
		if (ComponentPoses.IsValidIndex(BoneIndex))
		{
			MikanAvatarMath::WriteJoint(
				MikanAvatarMath::ComponentToModelPose(ComponentPoses[BoneIndex], ModelScale),
				&OutJointPoses[JointIndex * MikanAvatarMath::kFloatsPerJoint]);
		}
	}

	// The weights array follows the mesh's morph targets once the mesh has been posed
	const TArray<float>& MeshMorphWeights = ResolvedMeshComponent->MorphTargetWeights;
	OutMorphWeights.SetNumUninitialized(MorphTargetNames.Num());
	for (int32 MorphIndex = 0; MorphIndex < OutMorphWeights.Num(); ++MorphIndex)
	{
		OutMorphWeights[MorphIndex] =
			MeshMorphWeights.IsValidIndex(MorphIndex) ? FMath::Clamp(MeshMorphWeights[MorphIndex], 0.f, 1.f) : 0.f;
	}

	return true;
}

void UMikanRecordableAvatarComponent::DescribeJoints(TArray<FString>& OutLines) const
{
	const USkeletalMesh* PoseSourceMesh = StructurePoseSourceMesh.Get();
	if (!bStructureBuilt || !PoseSourceMesh)
	{
		return;
	}

	TArray<FTransform> ReferencePoses;
	ComposeReferencePose(PoseSourceMesh->GetRefSkeleton(), ReferencePoses);

	for (int32 JointIndex = 0; JointIndex < JointNames.Num(); ++JointIndex)
	{
		const int32 BoneIndex = JointBoneIndices[JointIndex];
		if (ReferencePoses.IsValidIndex(BoneIndex))
		{
			const FVector Location = ReferencePoses[BoneIndex].GetLocation();
			const FQuat Rotation = ReferencePoses[BoneIndex].GetRotation();
			OutLines.Add(FString::Printf(TEXT("%d %d %.6f %.6f %.6f %.7f %.7f %.7f %.7f %s"),
				JointIndex, BoneIndex, Location.X, Location.Y, Location.Z,
				Rotation.X, Rotation.Y, Rotation.Z, Rotation.W, *JointNames[JointIndex]));
		}
		else
		{
			OutLines.Add(FString::Printf(TEXT("%d -1 %s"), JointIndex, *JointNames[JointIndex]));
		}
	}
}
