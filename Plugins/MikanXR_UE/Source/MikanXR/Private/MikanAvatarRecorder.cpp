#include "MikanAvatarRecorder.h"
#include "MikanAvatarMath.h"
#include "MikanAvatarRequests.h"
#include "MikanAPI.h"
#include "MikanDataStore.h"
#include "MikanEngineSubsystem.h"
#include "MikanMath.h"
#include "MikanRecordableAvatarComponent.h"
#include "MikanRecordingEvents.h"
#include "IMikanXRModule.h"
#include "Components/SkeletalMeshComponent.h"

namespace
{
	FString ResultName(MikanAPIResult Result)
	{
		switch (Result)
		{
		case MikanAPIResult::Success: return TEXT("Success");
		case MikanAPIResult::GeneralError: return TEXT("GeneralError");
		case MikanAPIResult::Uninitialized: return TEXT("Uninitialized");
		case MikanAPIResult::InvalidParam: return TEXT("InvalidParam");
		case MikanAPIResult::RequestFailed: return TEXT("RequestFailed");
		case MikanAPIResult::NotConnected: return TEXT("NotConnected");
		case MikanAPIResult::SocketError: return TEXT("SocketError");
		case MikanAPIResult::Timeout: return TEXT("Timeout");
		case MikanAPIResult::Canceled: return TEXT("Canceled");
		case MikanAPIResult::NoData: return TEXT("NoData");
		case MikanAPIResult::MalformedParameters: return TEXT("MalformedParameters");
		default: return FString::Printf(TEXT("result %d"), (int32)Result);
		}
	}

	FString ToUnrealString(const Serialization::String& MikanString)
	{
		return FString(UTF8_TO_TCHAR(MikanString.getUtf8Value()));
	}

	// The avatar requests other than the uploads are answered inside the client SDK before the
	// call returns, so waiting on one does not wait on the editor
	MikanAPIResult SendLocalRequest(MikanRequest& Request)
	{
		UMikanEngineSubsystem* Subsystem = UMikanEngineSubsystem::Get();
		IMikanAPI* MikanAPI = Subsystem ? Subsystem->GetMikanAPI() : nullptr;
		if (!MikanAPI)
		{
			return MikanAPIResult::Uninitialized;
		}

		const MikanResponsePtr Response = MikanAPI->sendRequest(Request).fetchResponse();
		return Response ? Response->resultCode : MikanAPIResult::GeneralError;
	}

	void AssignNames(const TArray<FString>& Names, Serialization::List<Serialization::String>& OutNames)
	{
		OutNames.resize(Names.Num());
		for (int32 Index = 0; Index < Names.Num(); ++Index)
		{
			OutNames[Index].setUtf8Value(TCHAR_TO_UTF8(*Names[Index]));
		}
	}
}

void FMikanAvatarRecorder::BeginRecording(const FString& InRecordingId)
{
	bRecordingActive = true;
	bAnyShotOpened = false;
	RecordingId = InRecordingId;
	ShotIndex = 0;
	ShotCameraId = INVALID_MIKAN_ID;
	Registered.Reset();
	Identities.Reset();
	Refused.Reset();
	Models.Reset();
	NoModelLogged.Reset();
	NextAvatarId = 1;
	bPoseFailureLogged = false;
}

void FMikanAvatarRecorder::HandleRecordingStarted(const MikanRecordingStartedEvent& StartedEvent)
{
	// A start with no stop before it leaves the earlier recording's buffers closed and never
	// uploaded
	if (bRecordingActive)
	{
		UE_LOG(MikanXRLog, Warning,
			TEXT("MikanAvatarRecorder: recording %s never stopped, so its avatar data stays unsent"), *RecordingId);
		CloseBuffer();
	}

	BeginRecording(ToUnrealString(StartedEvent.recording_id));
	UE_LOG(MikanXRLog, Log, TEXT("MikanAvatarRecorder: recording %s started"), *RecordingId);
}

void FMikanAvatarRecorder::HandleShotStarted(const MikanRecordingShotStartedEvent& ShotStartedEvent, const FAvatarList& Avatars)
{
	const FString EventRecordingId = ToUnrealString(ShotStartedEvent.recording_id);

	// A shot start with no stop before it closes the earlier shot, which still uploads with
	// the recording
	CloseBuffer();

	// A shot of a recording whose start this client missed begins that recording here
	if (!bRecordingActive || EventRecordingId != RecordingId)
	{
		if (bRecordingActive)
		{
			UE_LOG(MikanXRLog, Warning,
				TEXT("MikanAvatarRecorder: shot %d of recording %s arrived while recording %s, whose avatar data stays unsent"),
				ShotStartedEvent.shot_index, *EventRecordingId, *RecordingId);
		}

		BeginRecording(EventRecordingId);
	}

	ShotIndex = ShotStartedEvent.shot_index;
	ShotCameraId = ShotStartedEvent.camera_id;
	ShotPoseCount = 0;
	++ShotSerial;

	OpenAvatarDataBuffer OpenRequest;
	OpenRequest.recording_id.setUtf8Value(TCHAR_TO_UTF8(*RecordingId));
	OpenRequest.shot_index = ShotIndex;

	const MikanAPIResult Result = SendLocalRequest(OpenRequest);
	if (Result != MikanAPIResult::Success)
	{
		UE_LOG(MikanXRLog, Warning,
			TEXT("MikanAvatarRecorder: shot %d of recording %s started, but the avatar data buffer did not open (%s)"),
			ShotIndex, *RecordingId, *ResultName(Result));
		return;
	}

	bShotOpen = true;
	bAnyShotOpened = true;
	UE_LOG(MikanXRLog, Log,
		TEXT("MikanAvatarRecorder: shot %d of recording %s started on scene %d camera %d at %g fps"),
		ShotIndex, *RecordingId, ShotStartedEvent.scene_id, ShotCameraId, ShotStartedEvent.frame_rate);

	SweepAvatars(Avatars);
}

void FMikanAvatarRecorder::HandleShotStopped(const MikanRecordingShotStoppedEvent& ShotStoppedEvent)
{
	if (!bShotOpen || ToUnrealString(ShotStoppedEvent.recording_id) != RecordingId || ShotStoppedEvent.shot_index != ShotIndex)
	{
		return;
	}

	CloseBuffer();
	UE_LOG(MikanXRLog, Log,
		TEXT("MikanAvatarRecorder: shot %d of recording %s stopped with %lld poses"), ShotIndex, *RecordingId, ShotPoseCount);
}

void FMikanAvatarRecorder::HandleRecordingStopped(const MikanRecordingStoppedEvent& StoppedEvent)
{
	if (!bRecordingActive)
	{
		return;
	}

	const FString EventRecordingId = ToUnrealString(StoppedEvent.recording_id);
	if (EventRecordingId != RecordingId)
	{
		UE_LOG(MikanXRLog, Warning,
			TEXT("MikanAvatarRecorder: recording %s stopped while the avatars record %s, ignored"), *EventRecordingId, *RecordingId);
		return;
	}

	// A last shot with no stop of its own closes here
	CloseBuffer();
	bRecordingActive = false;

	if (!bAnyShotOpened)
	{
		UE_LOG(MikanXRLog, Log,
			TEXT("MikanAvatarRecorder: recording %s stopped with no avatar data buffer opened, nothing to upload"), *RecordingId);
		return;
	}

	UE_LOG(MikanXRLog, Log,
		TEXT("MikanAvatarRecorder: recording %s stopped, uploading every shot's avatar data and %d models"),
		*RecordingId, Models.Num());

	// The buffers go first, then each distinct model by its path
	UploadAvatarDataBuffer DataRequest;
	DataRequest.recording_id.setUtf8Value(TCHAR_TO_UTF8(*RecordingId));
	SendUpload(DataRequest, FString::Printf(TEXT("the avatar data of recording %s"), *RecordingId));

	for (const FRecordedModel& Model : Models)
	{
		UploadAvatarModel ModelRequest;
		ModelRequest.recording_id.setUtf8Value(TCHAR_TO_UTF8(*RecordingId));
		ModelRequest.model_sha256.setUtf8Value(TCHAR_TO_UTF8(*Model.Sha256));
		ModelRequest.model_path.setUtf8Value(TCHAR_TO_UTF8(*Model.Path));
		SendUpload(ModelRequest, FString::Printf(TEXT("model %s from %s"), *Model.Sha256, *Model.Path));
	}
}

void FMikanAvatarRecorder::HandleDisconnected(const TCHAR* Reason)
{
	if (!bRecordingActive && !bShotOpen)
	{
		return;
	}

	CloseBuffer();
	if (bRecordingActive)
	{
		UE_LOG(MikanXRLog, Warning,
			TEXT("MikanAvatarRecorder: %s while recording %s, whose avatar data stays unsent"), Reason, *RecordingId);
	}
	bRecordingActive = false;
}

// An upload's response arrives once the upload has ended, which the engine subsystem's request
// pump waits for without a deadline
void FMikanAvatarRecorder::SendUpload(MikanRequest& Request, const FString& Label)
{
	UMikanEngineSubsystem* Subsystem = UMikanEngineSubsystem::Get();
	const UMikanEngineSubsystem::FMikanRequestHandle Handle = Subsystem
		? Subsystem->SendRequestAsync(
			Request,
			[Label](const MikanResponsePtr& Response)
			{
				if (Response->resultCode == MikanAPIResult::Success)
				{
					UE_LOG(MikanXRLog, Log, TEXT("MikanAvatarRecorder: uploaded %s"), *Label);
				}
				else if (Response->resultCode == MikanAPIResult::NoData)
				{
					UE_LOG(MikanXRLog, Log, TEXT("MikanAvatarRecorder: nothing to upload for %s"), *Label);
				}
				else
				{
					UE_LOG(MikanXRLog, Warning,
						TEXT("MikanAvatarRecorder: the upload of %s failed (%s)"), *Label, *ResultName(Response->resultCode));
				}
			},
			0.f)
		: 0;

	if (Handle == 0)
	{
		UE_LOG(MikanXRLog, Warning, TEXT("MikanAvatarRecorder: the upload of %s could not start"), *Label);
	}
}

// Closes the open shot's buffer, which joins the recording's closed buffers the stop uploads,
// and forgets who was registered in it
void FMikanAvatarRecorder::CloseBuffer()
{
	if (!bShotOpen)
	{
		return;
	}

	CloseAvatarDataBuffer CloseRequest;
	const MikanAPIResult Result = SendLocalRequest(CloseRequest);
	if (Result != MikanAPIResult::Success)
	{
		UE_LOG(MikanXRLog, Warning,
			TEXT("MikanAvatarRecorder: closing the avatar data buffer of shot %d of recording %s failed (%s)"),
			ShotIndex, *RecordingId, *ResultName(Result));
	}

	bShotOpen = false;
	Registered.Reset();
}

void FMikanAvatarRecorder::SampleCapture(
	int32 CameraId,
	const FTransform& StageToWorld,
	float MetersToUU,
	const FAvatarList& Avatars,
	TArray<FMikanAvatarPoseSample>& OutSamples)
{
	OutSamples.Reset();
	if (!bShotOpen)
	{
		return;
	}

	SweepAvatars(Avatars);

	// Poses belong to the pictures of the shot's camera alone
	if (CameraId != ShotCameraId)
	{
		return;
	}

	for (const FRegisteredAvatar& RegisteredAvatar : Registered)
	{
		const UMikanRecordableAvatarComponent* Avatar = RegisteredAvatar.Avatar.Get();
		const USkeletalMeshComponent* MeshComponent = Avatar ? Avatar->GetResolvedMeshComponent() : nullptr;
		if (!MeshComponent)
		{
			continue;
		}

		FMikanAvatarPoseSample Sample;
		if (!Avatar->SamplePose(Sample.JointPoses, Sample.MorphWeights))
		{
			continue;
		}

		const FTransform ComponentInStage = MeshComponent->GetComponentTransform().GetRelativeTransform(StageToWorld);
		Sample.AvatarId = RegisteredAvatar.AvatarId;
		Sample.ShotSerial = ShotSerial;
		Sample.RootTransform = MikanAvatarMath::ComposeRootTransform(
			FMikanMath::FTransformToMikanTransform(ComponentInStage, MetersToUU), Avatar->GetModelScale(), MetersToUU);
		OutSamples.Add(MoveTemp(Sample));
	}
}

void FMikanAvatarRecorder::WriteCapture(int64 ClientFrameIndex, const TArray<FMikanAvatarPoseSample>& Samples)
{
	if (!bShotOpen)
	{
		return;
	}

	for (const FMikanAvatarPoseSample& Sample : Samples)
	{
		// A capture that began in an earlier shot publishes into this one with poses laid out
		// for that shot's registrations
		if (Sample.ShotSerial != ShotSerial)
		{
			continue;
		}

		// An avatar that unregistered between the capture and its publish has no layout to
		// write the pose with
		const bool bStillRegistered = Registered.ContainsByPredicate(
			[&Sample](const FRegisteredAvatar& RegisteredAvatar) { return RegisteredAvatar.AvatarId == Sample.AvatarId; });
		if (!bStillRegistered)
		{
			continue;
		}

		WriteAvatarPose PoseRequest;
		PoseRequest.avatar_id = Sample.AvatarId;
		PoseRequest.client_frame_index = ClientFrameIndex;
		PoseRequest.root_transform = Sample.RootTransform;
		PoseRequest.joint_poses.assign(Sample.JointPoses.GetData(), Sample.JointPoses.GetData() + Sample.JointPoses.Num());
		PoseRequest.morph_weights.assign(Sample.MorphWeights.GetData(), Sample.MorphWeights.GetData() + Sample.MorphWeights.Num());

		const MikanAPIResult Result = SendLocalRequest(PoseRequest);
		if (Result == MikanAPIResult::Success)
		{
			++ShotPoseCount;
		}
		else if (!bPoseFailureLogged)
		{
			bPoseFailureLogged = true;
			UE_LOG(MikanXRLog, Warning,
				TEXT("MikanAvatarRecorder: writing avatar %d's pose at client frame %lld failed (%s, logged once)"),
				Sample.AvatarId, ClientFrameIndex, *ResultName(Result));
		}
	}
}

// An avatar registered as it stands stays. One that is gone, disabled, or stands as another
// model or other joints unregisters. One that stands unregistered registers. An avatar whose
// model is still being read waits for it.
void FMikanAvatarRecorder::SweepAvatars(const FAvatarList& Avatars)
{
	for (FRegisteredAvatar& RegisteredAvatar : Registered)
	{
		RegisteredAvatar.bSeen = false;
	}

	const int32 RegisteredCount = Registered.Num();
	for (UMikanRecordableAvatarComponent* Avatar : Avatars)
	{
		if (!Avatar || !Avatar->bRecordingEnabled || !Avatar->RefreshStructureIfChanged())
		{
			continue;
		}

		const FString& ModelSha256 = Avatar->GetModelSha256();
		const int32 StructureVersion = Avatar->GetStructureVersion();

		bool bFound = false;
		for (int32 Index = 0; Index < RegisteredCount; ++Index)
		{
			FRegisteredAvatar& RegisteredAvatar = Registered[Index];
			if (RegisteredAvatar.Avatar.Get() == Avatar && RegisteredAvatar.ModelSha256 == ModelSha256
				&& RegisteredAvatar.StructureVersion == StructureVersion)
			{
				RegisteredAvatar.bSeen = true;
				bFound = true;
			}
		}

		if (bFound || FindIdentity(Refused, Avatar, ModelSha256, StructureVersion) != INDEX_NONE)
		{
			continue;
		}

		if (!RegisterAvatar(Avatar, ModelSha256, StructureVersion))
		{
			FAvatarIdentity& RefusedIdentity = Refused.AddDefaulted_GetRef();
			RefusedIdentity.Avatar = Avatar;
			RefusedIdentity.ModelSha256 = ModelSha256;
			RefusedIdentity.StructureVersion = StructureVersion;
		}
	}

	for (int32 Index = Registered.Num() - 1; Index >= 0; --Index)
	{
		if (Registered[Index].bSeen)
		{
			continue;
		}

		::UnregisterAvatar UnregisterRequest;
		UnregisterRequest.avatar_id = Registered[Index].AvatarId;

		const MikanAPIResult Result = SendLocalRequest(UnregisterRequest);
		if (Result != MikanAPIResult::Success)
		{
			UE_LOG(MikanXRLog, Warning,
				TEXT("MikanAvatarRecorder: unregistering avatar %d failed (%s)"), Registered[Index].AvatarId, *ResultName(Result));
		}
		else
		{
			UE_LOG(MikanXRLog, Log, TEXT("MikanAvatarRecorder: unregistered avatar %d"), Registered[Index].AvatarId);
		}

		Registered.RemoveAt(Index);
	}
}

int32 FMikanAvatarRecorder::FindIdentity(
	const TArray<FAvatarIdentity>& Identities,
	const UMikanRecordableAvatarComponent* Avatar,
	const FString& ModelSha256,
	int32 StructureVersion)
{
	return Identities.IndexOfByPredicate(
		[&](const FAvatarIdentity& Identity)
		{
			return Identity.Avatar.Get() == Avatar && Identity.ModelSha256 == ModelSha256
				&& Identity.StructureVersion == StructureVersion;
		});
}

bool FMikanAvatarRecorder::RegisterAvatar(UMikanRecordableAvatarComponent* Avatar, const FString& ModelSha256, int32 StructureVersion)
{
	// The same avatar keeps its id from shot to shot of a recording
	const int32 IdentityIndex = FindIdentity(Identities, Avatar, ModelSha256, StructureVersion);
	const bool bIsNewIdentity = IdentityIndex == INDEX_NONE;
	const int32 AvatarId = bIsNewIdentity ? NextAvatarId++ : Identities[IdentityIndex].AvatarId;
	if (bIsNewIdentity)
	{
		FAvatarIdentity& Identity = Identities.AddDefaulted_GetRef();
		Identity.Avatar = Avatar;
		Identity.ModelSha256 = ModelSha256;
		Identity.StructureVersion = StructureVersion;
		Identity.AvatarId = AvatarId;
	}

	const FString AvatarName = Avatar->GetResolvedAvatarName();
	const TArray<int32>& JointParents = Avatar->GetJointParents();
	const TArray<float>& RestPose = Avatar->GetRestPose();

	::RegisterAvatar RegisterRequest;
	RegisterRequest.avatar_id = AvatarId;
	RegisterRequest.name.setUtf8Value(TCHAR_TO_UTF8(*AvatarName));
	RegisterRequest.model_sha256.setUtf8Value(TCHAR_TO_UTF8(*ModelSha256));
	AssignNames(Avatar->GetJointNames(), RegisterRequest.joint_names);
	RegisterRequest.joint_parents.assign(JointParents.GetData(), JointParents.GetData() + JointParents.Num());
	RegisterRequest.rest_pose.assign(RestPose.GetData(), RestPose.GetData() + RestPose.Num());
	AssignNames(Avatar->GetMorphTargetNames(), RegisterRequest.morph_target_names);

	const MikanAPIResult Result = SendLocalRequest(RegisterRequest);
	if (Result != MikanAPIResult::Success)
	{
		UE_LOG(MikanXRLog, Warning,
			TEXT("MikanAvatarRecorder: registering avatar %d (%s) failed (%s)"), AvatarId, *AvatarName, *ResultName(Result));
		return false;
	}

	FRegisteredAvatar& RegisteredAvatar = Registered.AddDefaulted_GetRef();
	RegisteredAvatar.Avatar = Avatar;
	RegisteredAvatar.ModelSha256 = ModelSha256;
	RegisteredAvatar.StructureVersion = StructureVersion;
	RegisteredAvatar.AvatarId = AvatarId;
	RegisteredAvatar.bSeen = true;

	const FString& ModelPath = Avatar->GetResolvedModelFilePath();
	if (!ModelSha256.IsEmpty() && !ModelPath.IsEmpty())
	{
		const bool bListed = Models.ContainsByPredicate(
			[&ModelSha256](const FRecordedModel& Model) { return Model.Sha256 == ModelSha256; });
		if (!bListed)
		{
			FRecordedModel& Model = Models.AddDefaulted_GetRef();
			Model.Sha256 = ModelSha256;
			Model.Path = ModelPath;
		}
	}
	else if (!NoModelLogged.Contains(Avatar))
	{
		NoModelLogged.Add(Avatar);
		UE_LOG(MikanXRLog, Warning,
			TEXT("MikanAvatarRecorder: %s has no model file, so its poses record but a renderer has no model to put them on"),
			*AvatarName);
	}

	if (bIsNewIdentity)
	{
		UE_LOG(MikanXRLog, Log,
			TEXT("MikanAvatarRecorder: registered avatar %d (%s, model %s, %d joints, %d of them with no bone, %d morph targets)"),
			AvatarId, *AvatarName, ModelSha256.IsEmpty() ? TEXT("none") : *ModelSha256,
			Avatar->GetJointNames().Num(), Avatar->GetUnmappedJointCount(), Avatar->GetMorphTargetNames().Num());
	}

	return true;
}

void FMikanAvatarRecorder::Describe(TArray<FString>& OutLines) const
{
	Mikan::AppendDescribeLine(OutLines, TEXT("recorder_recording"), bRecordingActive);
	Mikan::AppendDescribeLine(OutLines, TEXT("recorder_recording_id"), RecordingId);
	Mikan::AppendDescribeLine(OutLines, TEXT("recorder_shot_open"), bShotOpen);
	Mikan::AppendDescribeLine(OutLines, TEXT("recorder_shot_index"), ShotIndex);
	Mikan::AppendDescribeLine(OutLines, TEXT("recorder_shot_camera_id"), ShotCameraId);
	OutLines.Add(FString::Printf(TEXT("recorder_shot_pose_count %lld"), ShotPoseCount));
	Mikan::AppendDescribeLine(OutLines, TEXT("recorder_registered_avatars"), Registered.Num());
	Mikan::AppendDescribeLine(OutLines, TEXT("recorder_models"), Models.Num());
}
