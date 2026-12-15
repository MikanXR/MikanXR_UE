#include "MikanAvatarMath.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace
{
	// A binary glTF file opens with a 12 byte header (magic, version, total length), and each
	// chunk after it with its byte length and its type
	constexpr uint32 kGlbMagic = 0x46546C67; // "glTF"
	constexpr uint32 kGlbJsonChunkType = 0x4E4F534A; // "JSON"
	constexpr int64 kGlbHeaderBytes = 12;
	constexpr int64 kGlbChunkHeaderBytes = 8;

	uint32 ReadLittleEndianUint32(const uint8* Bytes)
	{
		return (uint32)Bytes[0] | ((uint32)Bytes[1] << 8) | ((uint32)Bytes[2] << 16) | ((uint32)Bytes[3] << 24);
	}

	bool ReadNumberArray(const TSharedPtr<FJsonObject>& Object, const TCHAR* FieldName, int32 Count, double* OutValues)
	{
		const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
		if (!Object->TryGetArrayField(FieldName, Values) || Values->Num() != Count)
		{
			return false;
		}

		for (int32 Index = 0; Index < Count; ++Index)
		{
			if (!(*Values)[Index].IsValid() || !(*Values)[Index]->TryGetNumber(OutValues[Index]))
			{
				return false;
			}
		}

		return true;
	}

	FMatrix ReadNodeLocalMatrix(const TSharedPtr<FJsonObject>& NodeObject)
	{
		// glTF stores a matrix column major for column vectors, which read in the same order is
		// the row major matrix for row vectors
		double MatrixValues[16];
		if (ReadNumberArray(NodeObject, TEXT("matrix"), 16, MatrixValues))
		{
			FMatrix Matrix;
			for (int32 Row = 0; Row < 4; ++Row)
			{
				for (int32 Column = 0; Column < 4; ++Column)
				{
					Matrix.M[Row][Column] = MatrixValues[Row * 4 + Column];
				}
			}

			return Matrix;
		}

		double Translation[3] = {0.0, 0.0, 0.0};
		double Rotation[4] = {0.0, 0.0, 0.0, 1.0};
		double Scale[3] = {1.0, 1.0, 1.0};
		ReadNumberArray(NodeObject, TEXT("translation"), 3, Translation);
		ReadNumberArray(NodeObject, TEXT("rotation"), 4, Rotation);
		ReadNumberArray(NodeObject, TEXT("scale"), 3, Scale);

		FQuat RotationQuat(Rotation[0], Rotation[1], Rotation[2], Rotation[3]);
		RotationQuat.Normalize();

		return FTransform(
			RotationQuat,
			FVector(Translation[0], Translation[1], Translation[2]),
			FVector(Scale[0], Scale[1], Scale[2])).ToMatrixWithScale();
	}

	void AppendTargetNames(const TSharedPtr<FJsonObject>& Object, TArray<FString>& InOutNames, bool& bOutFound)
	{
		const TSharedPtr<FJsonObject>* Extras = nullptr;
		const TArray<TSharedPtr<FJsonValue>>* TargetNames = nullptr;
		if (!Object->TryGetObjectField(TEXT("extras"), Extras) || !(*Extras)->TryGetArrayField(TEXT("targetNames"), TargetNames))
		{
			return;
		}

		bOutFound = true;
		for (const TSharedPtr<FJsonValue>& TargetName : *TargetNames)
		{
			FString Name;
			if (TargetName.IsValid() && TargetName->TryGetString(Name))
			{
				InOutNames.AddUnique(Name);
			}
		}
	}

	// VRM 0.x lists the humanoid's bones as {bone, node} entries, and VRM 1.0 as an object keyed
	// by the bone's name
	void ReadVrmHumanoid(const TSharedPtr<FJsonObject>& Root, FMikanAvatarModel& OutModel)
	{
		const TSharedPtr<FJsonObject>* Extensions = nullptr;
		if (!Root->TryGetObjectField(TEXT("extensions"), Extensions))
		{
			return;
		}

		const TSharedPtr<FJsonObject>* Vrm = nullptr;
		const TSharedPtr<FJsonObject>* Humanoid = nullptr;
		if ((*Extensions)->TryGetObjectField(TEXT("VRMC_vrm"), Vrm))
		{
			OutModel.VrmMajorVersion = 1;

			const TSharedPtr<FJsonObject>* HumanBones = nullptr;
			const TSharedPtr<FJsonObject>* Hips = nullptr;
			if ((*Vrm)->TryGetObjectField(TEXT("humanoid"), Humanoid)
				&& (*Humanoid)->TryGetObjectField(TEXT("humanBones"), HumanBones)
				&& (*HumanBones)->TryGetObjectField(TEXT("hips"), Hips))
			{
				(*Hips)->TryGetNumberField(TEXT("node"), OutModel.HipsNodeIndex);
			}
		}
		else if ((*Extensions)->TryGetObjectField(TEXT("VRM"), Vrm))
		{
			OutModel.VrmMajorVersion = 0;

			const TArray<TSharedPtr<FJsonValue>>* HumanBones = nullptr;
			if ((*Vrm)->TryGetObjectField(TEXT("humanoid"), Humanoid) && (*Humanoid)->TryGetArrayField(TEXT("humanBones"), HumanBones))
			{
				for (const TSharedPtr<FJsonValue>& HumanBone : *HumanBones)
				{
					const TSharedPtr<FJsonObject>* HumanBoneObject = nullptr;
					FString BoneName;
					if (HumanBone.IsValid() && HumanBone->TryGetObject(HumanBoneObject)
						&& (*HumanBoneObject)->TryGetStringField(TEXT("bone"), BoneName) && BoneName == TEXT("hips"))
					{
						(*HumanBoneObject)->TryGetNumberField(TEXT("node"), OutModel.HipsNodeIndex);
					}
				}
			}
		}

		if (!OutModel.Nodes.IsValidIndex(OutModel.HipsNodeIndex))
		{
			OutModel.HipsNodeIndex = INDEX_NONE;
		}
	}
}

bool MikanAvatarMath::ExtractGltfJson(TConstArrayView64<uint8> FileBytes, FString& OutJson, FString& OutError)
{
	const uint8* Bytes = FileBytes.GetData();
	const int64 ByteCount = FileBytes.Num();

	if (ByteCount >= kGlbHeaderBytes && ReadLittleEndianUint32(Bytes) == kGlbMagic)
	{
		if (ByteCount < kGlbHeaderBytes + kGlbChunkHeaderBytes)
		{
			OutError = TEXT("the binary glTF file ends before its first chunk");
			return false;
		}

		const int64 ChunkBytes = ReadLittleEndianUint32(Bytes + kGlbHeaderBytes);
		const uint32 ChunkType = ReadLittleEndianUint32(Bytes + kGlbHeaderBytes + 4);
		const int64 ChunkStart = kGlbHeaderBytes + kGlbChunkHeaderBytes;
		if (ChunkType != kGlbJsonChunkType)
		{
			OutError = TEXT("the binary glTF file's first chunk is not JSON");
			return false;
		}
		if (ChunkBytes > ByteCount - ChunkStart || ChunkBytes > MAX_int32)
		{
			OutError = TEXT("the binary glTF file's JSON chunk runs past the end of the file");
			return false;
		}

		const FUTF8ToTCHAR Converted((const ANSICHAR*)(Bytes + ChunkStart), (int32)ChunkBytes);
		OutJson = FString(Converted.Length(), Converted.Get());
		return true;
	}

	// A text glTF file is JSON from its first byte, after an optional byte order mark
	int64 TextStart = 0;
	if (ByteCount >= 3 && Bytes[0] == 0xEF && Bytes[1] == 0xBB && Bytes[2] == 0xBF)
	{
		TextStart = 3;
	}
	int64 FirstCharacter = TextStart;
	while (FirstCharacter < ByteCount && FChar::IsWhitespace((TCHAR)Bytes[FirstCharacter]))
	{
		++FirstCharacter;
	}
	if (FirstCharacter >= ByteCount || Bytes[FirstCharacter] != '{' || ByteCount - TextStart > MAX_int32)
	{
		OutError = TEXT("the file is neither a binary nor a text glTF file");
		return false;
	}

	const FUTF8ToTCHAR Converted((const ANSICHAR*)(Bytes + TextStart), (int32)(ByteCount - TextStart));
	OutJson = FString(Converted.Length(), Converted.Get());
	return true;
}

bool MikanAvatarMath::ParseGltfModel(const FString& Json, FMikanAvatarModel& OutModel, FString& OutError)
{
	OutModel = FMikanAvatarModel();

	TSharedPtr<FJsonObject> Root;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Json);
	if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
	{
		OutError = TEXT("the glTF JSON does not parse");
		return false;
	}

	const TArray<TSharedPtr<FJsonValue>>* Nodes = nullptr;
	if (Root->TryGetArrayField(TEXT("nodes"), Nodes))
	{
		OutModel.Nodes.SetNum(Nodes->Num());

		for (int32 NodeIndex = 0; NodeIndex < Nodes->Num(); ++NodeIndex)
		{
			const TSharedPtr<FJsonObject>* NodeObject = nullptr;
			if (!(*Nodes)[NodeIndex].IsValid() || !(*Nodes)[NodeIndex]->TryGetObject(NodeObject))
			{
				OutError = FString::Printf(TEXT("glTF node %d is not an object"), NodeIndex);
				return false;
			}

			FMikanAvatarModelNode& Node = OutModel.Nodes[NodeIndex];
			(*NodeObject)->TryGetStringField(TEXT("name"), Node.Name);
			Node.LocalMatrix = ReadNodeLocalMatrix(*NodeObject);

			// A node has one parent. The first node that lists it wins, and a node never
			// parents itself.
			const TArray<TSharedPtr<FJsonValue>>* Children = nullptr;
			if ((*NodeObject)->TryGetArrayField(TEXT("children"), Children))
			{
				for (const TSharedPtr<FJsonValue>& Child : *Children)
				{
					int32 ChildIndex = INDEX_NONE;
					if (Child.IsValid() && Child->TryGetNumber(ChildIndex) && ChildIndex != NodeIndex
						&& OutModel.Nodes.IsValidIndex(ChildIndex) && OutModel.Nodes[ChildIndex].ParentIndex == INDEX_NONE)
					{
						OutModel.Nodes[ChildIndex].ParentIndex = NodeIndex;
					}
				}
			}
		}
	}

	// A mesh names its morph targets in its own extras or in each primitive's. Every primitive
	// of a mesh has the same targets, so the first that names them speaks for the mesh.
	const TArray<TSharedPtr<FJsonValue>>* Meshes = nullptr;
	if (Root->TryGetArrayField(TEXT("meshes"), Meshes))
	{
		for (const TSharedPtr<FJsonValue>& Mesh : *Meshes)
		{
			const TSharedPtr<FJsonObject>* MeshObject = nullptr;
			if (!Mesh.IsValid() || !Mesh->TryGetObject(MeshObject))
			{
				continue;
			}

			bool bFound = false;
			AppendTargetNames(*MeshObject, OutModel.MorphTargetNames, bFound);

			const TArray<TSharedPtr<FJsonValue>>* Primitives = nullptr;
			if (!bFound && (*MeshObject)->TryGetArrayField(TEXT("primitives"), Primitives))
			{
				for (const TSharedPtr<FJsonValue>& Primitive : *Primitives)
				{
					const TSharedPtr<FJsonObject>* PrimitiveObject = nullptr;
					if (!bFound && Primitive.IsValid() && Primitive->TryGetObject(PrimitiveObject))
					{
						AppendTargetNames(*PrimitiveObject, OutModel.MorphTargetNames, bFound);
					}
				}
			}
		}
	}

	ReadVrmHumanoid(Root, OutModel);

	return true;
}

void MikanAvatarMath::OrderNodesParentsFirst(const FMikanAvatarModel& Model, TArray<int32>& OutNodeOrder, TArray<int32>& OutParents)
{
	const int32 NodeCount = Model.Nodes.Num();

	OutNodeOrder.Reset(NodeCount);
	OutParents.Reset(NodeCount);

	TArray<TArray<int32>> Children;
	Children.SetNum(NodeCount);
	for (int32 NodeIndex = 0; NodeIndex < NodeCount; ++NodeIndex)
	{
		const int32 ParentIndex = Model.Nodes[NodeIndex].ParentIndex;
		if (Model.Nodes.IsValidIndex(ParentIndex))
		{
			Children[ParentIndex].Add(NodeIndex);
		}
	}

	TArray<bool> Visited;
	Visited.Init(false, NodeCount);

	// A stack entry is a node and its parent's place in the order
	TArray<TPair<int32, int32>> Stack;
	auto VisitFrom = [&](int32 RootNodeIndex)
	{
		Stack.Push(TPair<int32, int32>(RootNodeIndex, INDEX_NONE));
		while (Stack.Num() > 0)
		{
			const TPair<int32, int32> Entry = Stack.Pop();
			if (Visited[Entry.Key])
			{
				continue;
			}

			Visited[Entry.Key] = true;
			const int32 OrderIndex = OutNodeOrder.Add(Entry.Key);
			OutParents.Add(Entry.Value);

			// Pushed last to first, so the first child is visited first
			const TArray<int32>& NodeChildren = Children[Entry.Key];
			for (int32 ChildIndex = NodeChildren.Num() - 1; ChildIndex >= 0; --ChildIndex)
			{
				Stack.Push(TPair<int32, int32>(NodeChildren[ChildIndex], OrderIndex));
			}
		}
	};

	for (int32 NodeIndex = 0; NodeIndex < NodeCount; ++NodeIndex)
	{
		if (!Model.Nodes.IsValidIndex(Model.Nodes[NodeIndex].ParentIndex))
		{
			VisitFrom(NodeIndex);
		}
	}

	// What is left sits on a cycle of parents, which a well formed file has none of. Each is
	// listed as a root so the joint count stays the file's node count.
	for (int32 NodeIndex = 0; NodeIndex < NodeCount; ++NodeIndex)
	{
		if (!Visited[NodeIndex])
		{
			Visited[NodeIndex] = true;
			OutNodeOrder.Add(NodeIndex);
			OutParents.Add(INDEX_NONE);
		}
	}
}

void MikanAvatarMath::ComposeRestPoses(const FMikanAvatarModel& Model, TArray<FMikanAvatarJointPose>& OutRestPoses)
{
	const int32 NodeCount = Model.Nodes.Num();

	TArray<int32> NodeOrder;
	TArray<int32> Parents;
	OrderNodesParentsFirst(Model, NodeOrder, Parents);

	TArray<FMatrix> GlobalMatrices;
	GlobalMatrices.SetNum(NodeCount);
	OutRestPoses.SetNum(NodeCount);

	for (int32 OrderIndex = 0; OrderIndex < NodeOrder.Num(); ++OrderIndex)
	{
		const int32 NodeIndex = NodeOrder[OrderIndex];
		const int32 ParentOrderIndex = Parents[OrderIndex];

		FMatrix& GlobalMatrix = GlobalMatrices[NodeIndex];
		GlobalMatrix = Model.Nodes[NodeIndex].LocalMatrix;
		if (ParentOrderIndex != INDEX_NONE)
		{
			GlobalMatrix = GlobalMatrix * GlobalMatrices[NodeOrder[ParentOrderIndex]];
		}

		FMikanAvatarJointPose& RestPose = OutRestPoses[NodeIndex];
		RestPose.Translation = GlobalMatrix.GetOrigin();

		// Scale is dropped, and a basis scaled to nothing reads as no rotation
		FMatrix RotationMatrix = GlobalMatrix;
		RotationMatrix.SetOrigin(FVector::ZeroVector);
		if (RotationMatrix.GetScaleVector().GetMin() > UE_KINDA_SMALL_NUMBER)
		{
			RotationMatrix.RemoveScaling();
			RestPose.Rotation = FQuat(RotationMatrix).GetNormalized();
		}
		else
		{
			RestPose.Rotation = FQuat::Identity;
		}

		// A VRM 1.0 file faces +Z, and model space faces -Z: the half turn about +Y negates x
		// and z of the translation and of the rotation's axis
		if (Model.VrmMajorVersion == 1)
		{
			RestPose.Translation = FVector(-RestPose.Translation.X, RestPose.Translation.Y, -RestPose.Translation.Z);
			RestPose.Rotation = FQuat(-RestPose.Rotation.X, RestPose.Rotation.Y, -RestPose.Rotation.Z, RestPose.Rotation.W);
		}
	}
}

void MikanAvatarMath::MakeDuplicateSuffixedNames(const TArray<FString>& Names, TArray<FString>& OutNames)
{
	TMap<FString, int32> Occurrences;

	OutNames.Reset(Names.Num());
	for (const FString& Name : Names)
	{
		int32& Occurrence = Occurrences.FindOrAdd(Name, 0);
		++Occurrence;

		OutNames.Add(Occurrence >= 2 ? FString::Printf(TEXT("%s_%02d"), *Name, Occurrence) : Name);
	}
}

FVector MikanAvatarMath::ComponentToModelTranslation(const FVector& ComponentTranslation, double ModelScale)
{
	const double ComponentToModel = 1.0 / (100.0 * ModelScale);

	return FVector(-ComponentTranslation.X, ComponentTranslation.Z, -ComponentTranslation.Y) * ComponentToModel;
}

FQuat MikanAvatarMath::ComponentToModelRotation(const FQuat& ComponentRotation)
{
	// The import map mirrors, so the rotation's axis takes the map and one more sign
	return FQuat(ComponentRotation.X, -ComponentRotation.Z, ComponentRotation.Y, ComponentRotation.W);
}

FMikanAvatarJointPose MikanAvatarMath::ComponentToModelPose(const FTransform& ComponentPose, double ModelScale)
{
	FMikanAvatarJointPose Pose;
	Pose.Rotation = ComponentToModelRotation(ComponentPose.GetRotation());
	Pose.Translation = ComponentToModelTranslation(ComponentPose.GetLocation(), ModelScale);

	return Pose;
}

void MikanAvatarMath::WriteJoint(const FMikanAvatarJointPose& Pose, float* OutJointFloats)
{
	OutJointFloats[0] = (float)Pose.Rotation.X;
	OutJointFloats[1] = (float)Pose.Rotation.Y;
	OutJointFloats[2] = (float)Pose.Rotation.Z;
	OutJointFloats[3] = (float)Pose.Rotation.W;
	OutJointFloats[4] = (float)Pose.Translation.X;
	OutJointFloats[5] = (float)Pose.Translation.Y;
	OutJointFloats[6] = (float)Pose.Translation.Z;
}

MikanMatrix4f MikanAvatarMath::ComposeRootTransform(const MikanTransform& ComponentInStage, double ModelScale, double MetersToUU)
{
	const double X = ComponentInStage.rotation.x;
	const double Y = ComponentInStage.rotation.y;
	const double Z = ComponentInStage.rotation.z;
	const double W = ComponentInStage.rotation.w;

	// The component's rotation as a matrix for column vectors, one row per line
	const double Rotation[3][3] = {
		{1.0 - 2.0 * (Y * Y + Z * Z), 2.0 * (X * Y - Z * W), 2.0 * (X * Z + Y * W)},
		{2.0 * (X * Y + Z * W), 1.0 - 2.0 * (X * X + Z * Z), 2.0 * (Y * Z - X * W)},
		{2.0 * (X * Z - Y * W), 2.0 * (Y * Z + X * W), 1.0 - 2.0 * (X * X + Y * Y)}};

	// Translation * Rotation * Scale * HalfTurn * ImportScale. The half turn about +Y negates
	// the model's x and z, so the product stays right handed.
	const double ImportScale = 100.0 * ModelScale / MetersToUU;
	const double ColumnScale[3] = {
		-ComponentInStage.scale.x * ImportScale,
		ComponentInStage.scale.y * ImportScale,
		-ComponentInStage.scale.z * ImportScale};

	MikanMatrix4f Result;
	Result.x0 = (float)(Rotation[0][0] * ColumnScale[0]);
	Result.x1 = (float)(Rotation[1][0] * ColumnScale[0]);
	Result.x2 = (float)(Rotation[2][0] * ColumnScale[0]);
	Result.x3 = 0.f;
	Result.y0 = (float)(Rotation[0][1] * ColumnScale[1]);
	Result.y1 = (float)(Rotation[1][1] * ColumnScale[1]);
	Result.y2 = (float)(Rotation[2][1] * ColumnScale[1]);
	Result.y3 = 0.f;
	Result.z0 = (float)(Rotation[0][2] * ColumnScale[2]);
	Result.z1 = (float)(Rotation[1][2] * ColumnScale[2]);
	Result.z2 = (float)(Rotation[2][2] * ColumnScale[2]);
	Result.z3 = 0.f;
	Result.w0 = ComponentInStage.position.x;
	Result.w1 = ComponentInStage.position.y;
	Result.w2 = ComponentInStage.position.z;
	Result.w3 = 1.f;

	return Result;
}
