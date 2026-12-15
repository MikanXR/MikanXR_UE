#pragma once

#include "CoreMinimal.h"
#include "MikanMathTypes.h"
#include "UObject/WeakObjectPtr.h"

class IMikanAPI;
class UMikanRecordableAvatarComponent;
struct MikanRecordingStartedEvent;
struct MikanRecordingStoppedEvent;
struct MikanRecordingShotStartedEvent;
struct MikanRecordingShotStoppedEvent;

// One avatar's pose as it stood when a camera capture began. It waits with the capture until
// the capture publishes, and is written then under the capture's client frame index.
struct FMikanAvatarPoseSample
{
	int32 AvatarId = 0;
	// The shot the avatar was registered in when sampled. A sample of an earlier shot is dropped.
	int32 ShotSerial = 0;
	MikanMatrix4f RootTransform;
	TArray<float> JointPoses;
	TArray<float> MorphWeights;
};

// Writes the level's UMikanRecordableAvatarComponent characters into the takes the Mikan editor
// records. The editor announces a recording and each of its shots. A shot opens a buffer in the
// client SDK's avatar data writer, every capture of the shot's camera appends each avatar's pose
// under that capture's client frame index, and once the recording stops the buffers and the
// avatars' model files upload to the editor, which joins the poses to the plate by that index.
//
// The set of avatars is followed capture by capture: an avatar that appears, changes its model
// or its joints, or goes away registers and unregisters as it does. An avatar keeps one id for
// a recording and registers again in each shot.
//
// The AMikanClient of a playing world owns one and feeds it.
class FMikanAvatarRecorder
{
public:
	using FAvatarList = TArray<TObjectPtr<UMikanRecordableAvatarComponent>>;

	void HandleRecordingStarted(const MikanRecordingStartedEvent& StartedEvent);
	void HandleShotStarted(const MikanRecordingShotStartedEvent& ShotStartedEvent, const FAvatarList& Avatars);
	void HandleShotStopped(const MikanRecordingShotStoppedEvent& ShotStoppedEvent);
	void HandleRecordingStopped(const MikanRecordingStoppedEvent& StoppedEvent);

	// The editor is gone, or the world stopped playing: the open shot's buffer closes and
	// nothing uploads
	void HandleDisconnected(const TCHAR* Reason);

	// Called as a camera's capture begins, while the level still stands as the capture sees it.
	// Fills OutSamples with each registered avatar's pose when the camera is the shot's.
	// StageToWorld is the transform the camera's pose is relative to.
	void SampleCapture(
		int32 CameraId,
		const FTransform& StageToWorld,
		float MetersToUU,
		const FAvatarList& Avatars,
		TArray<FMikanAvatarPoseSample>& OutSamples);

	// Called once the capture has published, with the client frame index it published under
	void WriteCapture(int64 ClientFrameIndex, const TArray<FMikanAvatarPoseSample>& Samples);

	// "<field> <value>" per line
	void Describe(TArray<FString>& OutLines) const;

private:
	struct FRegisteredAvatar
	{
		TWeakObjectPtr<UMikanRecordableAvatarComponent> Avatar;
		FString ModelSha256;
		int32 StructureVersion = 0;
		int32 AvatarId = 0;
		bool bSeen = false;
	};

	// An avatar as one model with one set of joints, which is what an id stands for
	struct FAvatarIdentity
	{
		TWeakObjectPtr<UMikanRecordableAvatarComponent> Avatar;
		FString ModelSha256;
		int32 StructureVersion = 0;
		int32 AvatarId = 0;
	};

	struct FRecordedModel
	{
		FString Sha256;
		FString Path;
	};

	void BeginRecording(const FString& InRecordingId);
	void CloseBuffer();
	void SweepAvatars(const FAvatarList& Avatars);
	bool RegisterAvatar(UMikanRecordableAvatarComponent* Avatar, const FString& ModelSha256, int32 StructureVersion);
	void SendUpload(struct MikanRequest& Request, const FString& Label);

	static int32 FindIdentity(
		const TArray<FAvatarIdentity>& Identities,
		const UMikanRecordableAvatarComponent* Avatar,
		const FString& ModelSha256,
		int32 StructureVersion);

	bool bRecordingActive = false;
	bool bAnyShotOpened = false;
	FString RecordingId;
	bool bShotOpen = false;
	int32 ShotSerial = 0;
	int32 ShotIndex = 0;
	int32 ShotCameraId = -1;
	// The poses written into the open shot, or into the last one once it closed
	int64 ShotPoseCount = 0;

	TArray<FRegisteredAvatar> Registered;
	TArray<FAvatarIdentity> Identities;
	TArray<FAvatarIdentity> Refused;
	TArray<FRecordedModel> Models;
	TArray<TWeakObjectPtr<UMikanRecordableAvatarComponent>> NoModelLogged;
	int32 NextAvatarId = 1;
	bool bPoseFailureLogged = false;
};
