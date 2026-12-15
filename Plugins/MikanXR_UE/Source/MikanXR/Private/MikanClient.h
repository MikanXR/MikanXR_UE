#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "MikanEngineSubsystem.h"
#include "MikanCameraEvents.h"
#include "MikanMath.h"
#include "GameFramework/Actor.h"

#include "MikanClient.generated.h"

USTRUCT()
struct FMikanCameraNewFrameEvent
{
	GENERATED_BODY()

	int32 CameraID= -1;
	FTransform CameraTransform;
	FMatrix ProjectionMatrix;
	float NearClippingPlaneUU= 0.f;
	float FarClippingPlaneUU= 0.f;
	float HorizontalFOVDegrees;
	// Size of the color buffer to render. Above the video resolution when the camera asks
	// for a supersample, which is why this is not the size of the video frame.
	int FrameWidth= 0;
	int FrameHeight= 0;
	// Size of the depth and shadow buffers to render, scaled independently of the color
	// buffer. The projection matrix is shared, so only the target size differs.
	int AuxWidth= 0;
	int AuxHeight= 0;
	int64_t FrameIndex= 0;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FMikanNewFrameEvent, const FMikanCameraNewFrameEvent&, NewFrameEvent);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FMikanCompositorEvent, int32, CompositorId, int32, CameraId);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FMikanActiveSceneChangeEvent, class AMikanSceneActor*, OldScene, class AMikanSceneActor*, NewScene);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FMikanRenderableEvent, class UMikanRenderableComponent*, Renderable);

USTRUCT()
struct FMikanSystemActors
{
	GENERATED_BODY()

	UPROPERTY()
	TMap<int32, AMikanTransformActor*> SpawnedActorsTable;
};

UCLASS()
class MIKANXR_API AMikanClient : public AActor
{
	GENERATED_BODY()

public:

	AMikanClient(const FObjectInitializer& ObjectInitializer);

	virtual void PostRegisterAllComponents() override;
	virtual void Destroyed() override;
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	UFUNCTION(BlueprintCallable, Category = "Mikan")
	void SetActiveMikanScene(class AMikanSceneActor* DesiredScene);

	UFUNCTION(BlueprintPure, Category = "Mikan")
	inline class AMikanSceneActor* GetActiveMikanScene() const { return ActiveMikanScene; }

	// Converts the metric camera state the editor sends into Unreal units. The frame event, the
	// properties event, and the properties response share every field but the frame index, so
	// one conversion serves all three.
	template <typename TCameraEvent>
	static FMikanCameraNewFrameEvent MakeUnrealCameraEvent(const TCameraEvent& CameraEvent, float MetersToUU, int64_t FrameIndex)
	{
		const FVector CameraPosition = FMikanMath::MikanVector3fToFVector(CameraEvent.camera_position) * MetersToUU;
		const FVector CameraForward = FMikanMath::MikanVector3fToFVector(CameraEvent.camera_forward);
		const FVector CameraUp = FMikanMath::MikanVector3fToFVector(CameraEvent.camera_up);
		const FQuat CameraQuat = FRotationMatrix::MakeFromXZ(CameraForward, CameraUp).ToQuat();
		const FTransform CameraTransformInScene(CameraQuat, CameraPosition);

		const float NearClippingPlaneUU = CameraEvent.z_bounds.x * MetersToUU;
		const float FarClippingPlaneUU = CameraEvent.z_bounds.y * MetersToUU;
		const FMatrix ProjectionMatrix =
			FMikanMath::ComputeProjectionMatFromCameraIntrinsics(
				CameraEvent.pixel_size.x,
				CameraEvent.pixel_size.y,
				CameraEvent.focal_length.x,
				CameraEvent.focal_length.y,
				CameraEvent.principal_point.x,
				CameraEvent.principal_point.y,
				NearClippingPlaneUU,
				FarClippingPlaneUU);

		// Extract the Horizontal FOV from the given ProjectionMatrix
		const float ExtractedHalfFOVX = FMath::Atan(1.f / ProjectionMatrix.M[0][0]);
		const float HorizontalFOVRadians = 2.f * ExtractedHalfFOVX;
		const float HorizontalFOVDegrees = FMath::RadiansToDegrees(HorizontalFOVRadians);

		FMikanCameraNewFrameEvent UnrealEvent = {};
		UnrealEvent.CameraID = CameraEvent.camera_id;
		UnrealEvent.CameraTransform = CameraTransformInScene;
		UnrealEvent.ProjectionMatrix= ProjectionMatrix;
		UnrealEvent.NearClippingPlaneUU= NearClippingPlaneUU;
		UnrealEvent.FarClippingPlaneUU= FarClippingPlaneUU;
		UnrealEvent.HorizontalFOVDegrees= HorizontalFOVDegrees;
		UnrealEvent.FrameWidth= CameraEvent.pixel_size.x;
		UnrealEvent.FrameHeight= CameraEvent.pixel_size.y;
		// An editor that predates the aux size leaves it zero, so fall back to the color size
		UnrealEvent.AuxWidth=
			CameraEvent.aux_pixel_size.x > 0 ? CameraEvent.aux_pixel_size.x : CameraEvent.pixel_size.x;
		UnrealEvent.AuxHeight=
			CameraEvent.aux_pixel_size.y > 0 ? CameraEvent.aux_pixel_size.y : CameraEvent.pixel_size.y;
		UnrealEvent.FrameIndex= FrameIndex;

		return UnrealEvent;
	}

	// Points the active scene at whichever scene the Mikan editor has current. Blueprints can
	// still override the choice afterwards through SetActiveMikanScene.
	void RefreshActiveSceneFromEditor();

	// Hides every scene subtree but the active one, minus any scene with Force Render set. The
	// editor's project viewport applies the same rule, so both sides show the same geometry.
	void RefreshSceneVisibility();

	IMikanAPI* GetMikanAPI() const;
	const MikanClientInfo* GetClientInfo() const;

	bool RegisterMikanRenderable(class UMikanRenderableComponent* Renderable);
	void UnregisterMikanRenderable(class UMikanRenderableComponent* Renderable);

	UFUNCTION(BlueprintPure, Category = "Mikan")
	inline TArray<class UMikanRenderableComponent*>& GetRegisteredMikanRenderables() { return RegisteredRenderables; }

	UFUNCTION(BlueprintPure, Category = "Mikan")
	const class AMikanTransformActor* GetTransformActorByIdConst(int32 TransformID) const;
	UFUNCTION(BlueprintPure, Category = "Mikan")
	class AMikanTransformActor* GetTransformActorById(int32 TransformID);

	inline const TMap<FString, FMikanSystemActors>& GetSystemActorTable() const { return SystemActorTable; }

	// The client's own index for each capture of each camera, which a publish carries as
	// client_frame_index and the avatar poses of that capture are written under. The counts
	// are held by the engine subsystem, so they outlive this actor.
	// Returns the index of the camera's next capture, counting from 0.
	int64 TakeClientFrameIndex(int32 CameraId);
	// The index the camera's last capture took, or -1 before its first
	int64 GetLastClientFrameIndex(int32 CameraId) const;

	// Avatar recording. A character's UMikanRecordableAvatarComponent registers itself here,
	// and while the editor records a take through a camera this client renders, each capture
	// of that camera carries the avatars' poses into the take.
	bool RegisterMikanAvatar(class UMikanRecordableAvatarComponent* Avatar);
	void UnregisterMikanAvatar(class UMikanRecordableAvatarComponent* Avatar);
	inline const TArray<TObjectPtr<class UMikanRecordableAvatarComponent>>& GetRegisteredMikanAvatars() const { return RegisteredAvatars; }

	// Called by a camera's capture actor as a capture begins, after its scene captures are
	// queued. StageToWorld is the transform the camera's pose is relative to.
	void SampleAvatarPoses(int32 CameraId, const FTransform& StageToWorld, TArray<struct FMikanAvatarPoseSample>& OutSamples);
	// Called once that capture has published, on the game thread
	void WriteAvatarPoses(int64 ClientFrameIndex, const TArray<struct FMikanAvatarPoseSample>& Samples);
	// "<field> <value>" per line of the avatar recorder's state
	void DescribeAvatarRecorder(TArray<FString>& OutLines) const;

	const FTransform* GetSavedStageTransform(int32 StageId) const;
	void SetSavedStageTransform(int32 StageId, const FTransform& Transform);

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Mikan")
	TSubclassOf<class AMikanAnchorActor> AnchorClass;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Mikan")
	TSubclassOf<class AMikanQuadStencilActor> QuadStencilClass;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Mikan")
	TSubclassOf<class AMikanBoxStencilActor> BoxStencilClass;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Mikan")
	TSubclassOf<class AMikanModelStencilActor> ModelStencilClass;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Mikan")
	TSubclassOf<class AMikanQuadShapeActor> QuadShapeClass;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Mikan")
	TSubclassOf<class AMikanBoxShapeActor> BoxShapeClass;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Mikan")
	TSubclassOf<class AMikanModelShapeActor> ModelShapeClass;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Mikan")
	TSubclassOf<class AMikanCameraActor> CameraClass;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Mikan")
	TSubclassOf<class AMikanSceneActor> SceneClass;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Mikan")
	TSubclassOf<class AMikanStageActor> StageClass;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Mikan")
	TSubclassOf<class AMikanRGBSpotLightActor> RGBSpotLightClass;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Mikan")
	TSubclassOf<class AMikanRGBPixelGridActor> RGBPixelGridCameraClass;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Mikan")
	TSubclassOf<class AMikanLightEnvironmentActor> LightEnvironmentClass;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Mikan|Materials")
	class UMaterialInterface* ModelStencilColorMaterial;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Mikan|Materials")
	class UMaterialInterface* ModelStencilDepthMaterial;
	// White, shadow-receiving catcher material used by the model-stencil shadow mesh. Authored
	// in-editor; the shadow capture renders this to produce the per-channel shadow (A/B) factor.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Mikan|Materials")
	class UMaterialInterface* ModelStencilShadowMaterial;
	// Parent material for texturing a model stencil's placement mesh with the texture embedded in
	// its geometry GLB (a depth proxy's captured frame or an occlusion mesh's atlas). Needs a
	// Texture parameter named "BaseTexture". Optional: when unset the placement mesh uses the
	// color material as before.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Mikan|Materials")
	class UMaterialInterface* ModelStencilTexturedPlacementMaterial;

	/**
	 * Divide material for the shadow A/B pass.
	 * Must expose two texture parameters named: "A"  and "B" (reference catcher)
	 * 
	 * "A": Shadowed catcher, lit with the character casting its shadow 
	 *      thus A = irradiance * shadowAttenuation
	 * "B": Unshadowed reference, catcher lit without the character
	 *      thus B = irradiance
	 * 
	 *  output = clamp((A + eps) / (B + eps), 0, 1)
	 *         = (irradiance * shadowAttenuation) / irradiance = shadowAttenuation
	 * 
	 * This material is drawn into the published shadow render target.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Mikan|Materials")
	class UMaterialInterface* ShadowDivideMaterial;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Mikan|Materials")
	class UMaterialInterface* ModelShapeColorMaterial;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Mikan|Materials")
	class UMaterialInterface* ModelShapeDepthMaterial;

	// Scene Events
	UPROPERTY(BlueprintAssignable)
	FMikanActiveSceneChangeEvent OnActiveSceneChanged;

	// Renderable Events
	UPROPERTY(BlueprintAssignable)
	FMikanRenderableEvent OnRenderableRegistered;
	UPROPERTY(BlueprintAssignable)
	FMikanRenderableEvent OnRenderableUnregistered;

	// Relayed events from UMikanEngineSubsystem (per-world subscribers bind here)
	UPROPERTY(BlueprintAssignable)
	FMikanSimpleEvent OnMikanConnected;
	UPROPERTY(BlueprintAssignable)
	FMikanSimpleEvent OnMikanDisconnected;
	UPROPERTY(BlueprintAssignable)
	FMikanSimpleEvent OnDMXDataChanged;

	UPROPERTY(BlueprintAssignable)
	FMikanScriptMessageEvent OnScriptMessage;

	// World-scaled camera frame event (positions converted from meters to Unreal Units)
	UPROPERTY(BlueprintAssignable)
	FMikanNewFrameEvent OnNewFrameEvent;

	// The same camera state without a frame to render it for, carried with FrameIndex -1.
	// The editor sends it for a free-running camera whenever the state changes.
	UPROPERTY(BlueprintAssignable)
	FMikanNewFrameEvent OnCameraPropertiesEvent;

	// A compositor began or stopped consuming frames for a camera
	UPROPERTY(BlueprintAssignable)
	FMikanCompositorEvent OnCompositorStarted;
	UPROPERTY(BlueprintAssignable)
	FMikanCompositorEvent OnCompositorStopped;

#if WITH_EDITOR
	// Outcome of the last editor-driven fetch. The details panel shows it so a fetch that never
	// gets its answers reads as a failure instead of as a button that did nothing.
	enum class EEditorFetchStatus : uint8
	{
		Idle,
		InProgress,
		Succeeded,
		Failed
	};

	void EditorRefetchFromMikan();
	void EditorClearMikanActors();

	inline EEditorFetchStatus GetEditorFetchStatus() const { return EditorFetchStatus; }
	inline const FString& GetEditorFetchMessage() const { return EditorFetchMessage; }
#endif
	
protected:
	void BindToEngineSubsystem();
	void UnbindFromEngineSubsystem();

	// Engine subsystem relay handlers
	UFUNCTION() 
	void HandleMikanConnected();
	UFUNCTION() 
	void HandleMikanDisconnected();
	UFUNCTION()
	void HandleDMXDataChanged();
	UFUNCTION() 
	void HandleScriptMessage(const FString& Message);
	void HandleCameraNewFrameRaw(const MikanCameraNewFrameEvent& NewFrameEvent);
	void HandleCameraNewPropertiesRaw(const struct MikanCameraNewPropertiesEvent& NewPropertiesEvent);
	void HandleCompositorStartedRaw(const struct MikanCompositorStartedEvent& StartedEvent);
	void HandleCompositorStoppedRaw(const struct MikanCompositorStoppedEvent& StoppedEvent);
	void HandleRecordingStartedRaw(const struct MikanRecordingStartedEvent& StartedEvent);
	void HandleRecordingShotStartedRaw(const struct MikanRecordingShotStartedEvent& ShotStartedEvent);
	void HandleRecordingShotStoppedRaw(const struct MikanRecordingShotStoppedEvent& ShotStoppedEvent);
	void HandleRecordingStoppedRaw(const struct MikanRecordingStoppedEvent& StoppedEvent);

	// Only the client of a playing world records avatars. The editor world's client hears the
	// same recording events and has no capture to write a pose beside.
	bool CanRecordAvatars() const;

	void SyncAllSpawnedActors();
	void HandleComponentListChanged(const UMikanComponentSystem* System);
	void HandleSystemDataChanged(const UMikanComponentSystem* System, const FString& FieldName);
	void SyncSystemSpawnedActors(const UMikanComponentSystem* System, bool bRefreshAttachments);
	void DespawnAllSpawnedActors();
	void RefreshAllSpawnedActorAttachments();
	UClass* GetMikanActorClassForSystem(const FString& SystemName) const;
	AMikanTransformActor* SpawnMikanActor(class UMikanTransformData* ComponentData);

	UPROPERTY()
	TMap<int32, FTransform> StageTransforms;

	UPROPERTY(Transient)
	class UMikanDataStore* DataStore = nullptr;

	// Table tracking all Mikan Transform Actors spawned by each system
	UPROPERTY(Transient)
	TMap<FString, FMikanSystemActors> SystemActorTable;

	UPROPERTY(Transient)
	class AMikanSceneActor* ActiveMikanScene = nullptr;
	UPROPERTY(Transient)
	TArray<class UMikanRenderableComponent*> RegisteredRenderables;

	UPROPERTY(Transient)
	TArray<TObjectPtr<class UMikanRecordableAvatarComponent>> RegisteredAvatars;

	TSharedPtr<class FMikanAvatarRecorder> AvatarRecorder;

#if WITH_EDITOR
	EEditorFetchStatus EditorFetchStatus = EEditorFetchStatus::Idle;
	FString EditorFetchMessage;
#endif
};
