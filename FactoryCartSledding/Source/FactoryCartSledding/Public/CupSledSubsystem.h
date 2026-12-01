#pragma once

#include "CoreMinimal.h"
#include "Core/SledCombo.h"
#include "Core/SledKeybinds.h"
#include "Core/SledProfileJson.h"
#include "Core/SledTrickCatalog.h"
#include "Core/SledTricksitLandmark.h"
#include "Core/SledTypes.h"
#include "Engine/CupSledAudioAdapter.h"
#include "Engine/CupSledCameraAdapter.h"
#include "Engine/CupSledSplineFinder.h"
#include "Engine/CupSledVanillaHudAdapter.h"
#include "Engine/CupSledVisualAdapter.h"
#include "InputCoreTypes.h"
#include "Styling/SlateColor.h"
#include "Subsystems/WorldSubsystem.h"
#include "CupSledSubsystem.generated.h"

#ifndef CUPSLED_ENABLE_LIVE_EDITOR
#define CUPSLED_ENABLE_LIVE_EDITOR 1
#endif

class AActor;
class AController;
class ACupSledNetConfigActor;
class ACupSledPlayerBridgeActor;
class ACupSledRespawnPointBuildable;
class ACupSledTricksitCamBuildable;
class AFGCharacterPlayer;
class AFGWheeledVehicle;
class AGameModeBase;
class APlayerController;
class APlayerState;
class FCupSledSimCallback;
class FPhysScene_Chaos;
class SCupSledLiveEditor;
class SCupSledRespawnEditor;
class SCupSledTrickHUD;
class SCupSledTricksitEditor;
class UFGItemDescriptor;
class UPhysicalMaterial;

struct FCupSledResolvedKeybinds
{
	FKey ThrottleFwd = EKeys::W;
	FKey BrakeBack = EKeys::S;
	FKey SteerLeft = EKeys::A;
	FKey SteerRight = EKeys::D;
	FKey AirYawLeft = EKeys::A;
	FKey AirYawRight = EKeys::D;
	FKey Ollie = EKeys::SpaceBar;
	FKey BarrelRoll = EKeys::F;
	FKey FlipTrickModifier = EKeys::LeftMouseButton;
	FKey GrabModifier = EKeys::RightMouseButton;
	FKey GrindReady = EKeys::LeftControl;
	FKey LeanForward = EKeys::LeftShift;
	FKey CameraOrbit = EKeys::MiddleMouseButton;
	FKey ToggleEditor = EKeys::F7;
	FKey ToggleControlsHints = EKeys::F6;
	FKey QuickMountSled = EKeys::E;
	FKey QuickRespawn = EKeys::R;
	FKey ToggleGrindTag = EKeys::Z;
	FKey ToggleVertTag = EKeys::G;
};

struct FCupSledLiveTelemetry
{
	bool bHasLocalDriver = false;
	double SpeedKmh = 0.0;
	double EdgeAngle = 0.0;
	double SlipDeg = 0.0;
	double BankDeg = 0.0;
	bool bGrounded = false;
	bool bAirborne = false;
	bool bGrinding = false;
	bool bBladeActive = false;
	bool bWipedOut = false;
	FString ActiveTrickLabel;
	FString GrindSurfaceLabel;
	int32 ComboBase = 0;
	int32 ComboMult = 0;
	int32 SessionScore = 0;
};

DECLARE_MULTICAST_DELEGATE_TwoParams(FOnCupSledTrickEvent, AFGWheeledVehicle* /*Cart*/,
                                     const CupSled::Core::FSledTrickEvent& /*Event*/);

/**
 * Per-world orchestrator converting all Factory Carts in-place into physics-driven
 * snowboards with multiplayer config replication and Tony Hawk-ready trick events.
 */
UCLASS()
class FACTORYCARTSLEDDING_API UCupSledSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

  public:
	UCupSledSubsystem();
	virtual ~UCupSledSubsystem() override;

	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;

	bool IsTrackedSled(const AFGWheeledVehicle* Cart) const;
	FCupSledCameraAdapter* GetCameraAdapter() const
	{
		return CameraAdapter.Get();
	}

	void SetExternalAimMode(bool bEnabled, float AdsZoomAlpha = 0.0f, float InAdsArmPullCm = 90.0f,
	                        float InAdsFovDeltaDeg = 14.0f);
	bool IsExternalAimMode() const
	{
		return bExternalAimMode;
	}
	int32 GetLocalSessionScore() const
	{
		return LocalComboState.SessionScore;
	}
	bool TrySpendLocalSessionScore(int32 Points);
	void ApplyExternalTrickScorePenalty(int32 ActiveBaseDrain, int32 SessionScoreDrain);
	bool GetSummitStartLocation(FVector& OutLocation) const;
	UStaticMeshComponent* GetVisualSledMesh(const AFGWheeledVehicle* Cart) const;
	AFGWheeledVehicle* GetLocalDrivenSled() const;

	void AccumulateGrabMouseDelta(const FVector2D& Delta);
	void AccumulateFlipMouseDelta(const FVector2D& Delta);
	void AccumulateGrindMouseDelta(const FVector2D& Delta);
	void AccumulateGroundRevertMouseDelta(const FVector2D& Delta);

	bool ShouldShowTrickHUD() const;
	FText GetHUDLandmarkBannerText() const;
	FText GetHUDPrimaryText() const;
	FSlateColor GetHUDPrimaryColor() const;
	FText GetHUDChainText() const;
	FText GetHUDSpeedText() const;
	float GetHUDGraceFraction() const;
	bool ShouldShowGraceBar() const;
	bool IsLocalRidingSwitch() const;
	bool ShouldShowSwitchBadge() const;
	FText GetHUDSwitchText() const;
	bool IsLocalRidingSwitchForBadge() const;
	bool ShouldShowControlsOverlay() const;
	FText GetControlsOverlayHeaderText() const;
	FText GetControlsOverlayBodyText() const;
	float GetRespawnHoldFraction() const;
	bool ShouldShowRespawnHoldIndicator() const;
	FText GetRespawnHoldText() const;
	bool ShouldShowBalanceMeter() const;
	float GetBalanceMeterNorm() const;
	bool IsBalanceMeterWarning() const;

	void SetHudDragEditMode(bool bEnabled);
	bool IsHudDragEditMode() const
	{
		return bHudDragEditMode;
	}
	void SetHudPreviewSample(bool bEnabled);
	bool IsHudPreviewSample() const
	{
		return bHudPreviewSample;
	}
	void SetPreviewVanillaHideInEditor(bool bEnabled)
	{
		bPreviewVanillaHideInEditor = bEnabled;
	}
	bool IsPreviewVanillaHideInEditor() const
	{
		return bPreviewVanillaHideInEditor;
	}
	uint32 GetHudStyleRevision() const
	{
		return HudStyleRevision;
	}
	void ResetHudStyleToDefaults();

	void PlayTestLandingSfx();
	void PlayTestWipeoutSfx();

	void OpenTricksitEditor(ACupSledTricksitCamBuildable* Target);
	void CloseTricksitEditor();
	void CloseTricksitEditorIfTarget(const ACupSledTricksitCamBuildable* Target);
	bool IsTricksitEditorOpen() const;
	void SubmitTricksitCamEdit(ACupSledTricksitCamBuildable* Target, const FString& Name, int32 BonusPoints,
	                           uint8 ConditionType, float RadiusCm, float CooldownSec, const FString& GapPairTag,
	                           uint8 GapRole, float VisibleDistanceCm = 6500.0f, bool bHiddenUntilDiscovered = false);
	ACupSledTricksitCamBuildable* SpawnTricksitCamForLocalPlayer(const FString& InName, int32 InBonusPoints = 1000,
	                                                             uint8 InConditionType = 0);
	void DismantleTricksitCam(ACupSledTricksitCamBuildable* Target);
	void GetWorldTricksitCams(TArray<ACupSledTricksitCamBuildable*>& OutCams) const;

	void OpenRespawnEditor(ACupSledRespawnPointBuildable* Target);
	void CloseRespawnEditor();
	void CloseRespawnEditorIfTarget(const ACupSledRespawnPointBuildable* Target);
	bool IsRespawnEditorOpen() const;
	void SubmitRespawnPointEdit(ACupSledRespawnPointBuildable* Target, const FString& PointName, int32 OrderIndex,
	                            bool bIsSummitStart, float VisibleDistanceCm);
	ACupSledRespawnPointBuildable* SpawnRespawnPointForLocalPlayer(const FString& InName = TEXT("Respawn Point"),
	                                                               int32 InOrderIndex = 1,
	                                                               bool bInIsSummitStart = false);
	void DismantleRespawnPoint(ACupSledRespawnPointBuildable* Target);
	void GetWorldRespawnPoints(TArray<ACupSledRespawnPointBuildable*>& OutPoints) const;
	bool HasAnyRespawnPoint() const;

	void SetRevealHiddenSpotsEnabled(bool bEnabled)
	{
		bRevealHiddenSpots = bEnabled;
	}
	bool IsRevealHiddenSpotsEnabled() const
	{
		return bRevealHiddenSpots;
	}

	void RequestQuickMountOrStowSled();
	void QuickMountOrStowSledOnAuthority(AFGCharacterPlayer* Player);
	bool RespawnPlayerToPointOnAuthority(AFGCharacterPlayer* Player, bool bSummitStart, FString& OutMessage);
	void OnClientRespawned(AFGWheeledVehicle* RespawnedCart, float TargetYawDeg, const FString& PointLabel);

	const CupSled::Core::FSledTuningConfig& GetActiveConfig() const
	{
		return ActiveProfile.Tuning;
	}
	const CupSled::Core::FSledFullProfile& GetActiveProfile() const
	{
		return ActiveProfile;
	}
	CupSled::Core::FSledFullProfile& GetMutableProfile()
	{
		return ActiveProfile;
	}
	const FCupSledResolvedKeybinds& GetResolvedKeybinds() const
	{
		return ResolvedKeys;
	}

	void NotifyTuningModified();
	void NotifyProfileModified();
	void NotifyHudStyleModified();
	void NotifyAudioSettingsModified();
	void NotifyKeybindsModified();
	void ResetTuningToDefaults();
	void ResetTricksToDefaults();
	void ResetKeybindsToDefaults();
	void ResetUserSettingsToDefaults();
	void ResetAllToDefaults();

	bool IsDevMenuUnlocked() const
	{
		return bDevMenuUnlocked;
	}
	bool TryUnlockDevMenu(const FString& Passcode);
	void LockDevMenu();

	void SetGrindTestMode(bool bEnabled);
	bool ApplyConfigPreset(const FString& PresetName, FString& OutMessage);
	bool SetTuningParam(const FString& ParamName, double Value, FString& OutMessage);
	bool SaveConfigToDisk(FString& OutPathOrError) const;
	bool LoadConfigFromDisk(FString& OutMessage);

	bool SaveUserSettingsToDisk(FString& OutPathOrError) const;
	bool LoadUserSettingsFromDisk(FString& OutMessage);

	bool SaveEditorProfileToDisk(FString& OutPathOrError);
	bool LoadEditorProfileFromDisk(FString& OutMessage);
	FString BuildFinalExportJsonString() const;
	bool ExportFinalProfileToDisk(FString& OutPathOrError) const;
	bool ExportFinalProfileToClipboard(FString& OutMessage) const;
	bool ImportProfileFromJsonString(const FString& JsonText, FString& OutMessage);
	bool ImportProfileFromClipboard(FString& OutMessage);

	static FString GetUserSettingsFilePath();
	static FString GetEditorProfileFilePath();
	static FString GetFinalExportFilePath();
	static FString GetPlaytestNotesFilePath();

	const FString& GetPlaytestNotesText() const
	{
		return PlaytestNotesText;
	}
	const FString& GetPlaytestNotesSaveStatus() const
	{
		return PlaytestNotesSaveStatus;
	}
	bool IsPlaytestNotesDirty() const
	{
		return bPlaytestNotesDirty;
	}
	void SetPlaytestNotesText(const FString& NewText);
	bool LoadPlaytestNotesFromDisk();
	bool SavePlaytestNotesToDisk(FString& OutPathOrError);
	bool SavePlaytestNotesIfDirty();
	FString BuildPlaytestNoteStamp() const;

	void OpenLiveEditor();
	void CloseLiveEditor();
	void ToggleLiveEditor();
	bool IsLiveEditorOpen() const;
	bool IsLiveEditorHovered() const;
	bool IsLiveEditorTakingKeyboardInput() const;
	bool IsLiveEditorCapturingKeybind() const;

	void SetLivePreviewTrick(bool bEnabled, uint8 TrickId = 0, bool bIsGrab = true, bool bIsCartFlip = false);
	bool IsLivePreviewTrickEnabled() const
	{
		return bLivePreviewPose;
	}
	uint8 GetLivePreviewTrickId() const
	{
		return LivePreviewTrickId;
	}
	bool IsLivePreviewTrickGrab() const
	{
		return bLivePreviewIsGrab;
	}
	bool IsLivePreviewTrickCartFlip() const
	{
		return bLivePreviewIsCartFlip;
	}

	void SetLivePreviewBank(bool bEnabled, float BankDeg = 0.0f);
	bool IsLivePreviewBankEnabled() const
	{
		return bLivePreviewBank;
	}
	float GetLivePreviewBankDeg() const
	{
		return LivePreviewBankDeg;
	}

	void SetLivePreviewCamYaw(float YawDeg);
	float GetLivePreviewCamYaw() const
	{
		return LivePreviewCamYawDeg;
	}

	FCupSledLiveTelemetry GetLiveTelemetry() const;

	void TriggerRagdollWipeoutOnAuthority(AFGWheeledVehicle* Cart, const FVector& LaunchVelocity, float DurationSec);
	void CancelWipeoutAndRemountOnAuthority(AFGCharacterPlayer* Player);
	void ToggleGrindTagOnAuthority(AFGCharacterPlayer* Player, const FVector& TraceStart, const FVector& TraceEnd);
	void OnClientGrindTagToggled(const FString& ToastMessage, const FVector& BoxCenter, const FVector& BoxExtent,
	                             const FQuat& BoxRot, bool bGrindEnabled);
	void ToggleVertTagOnAuthority(AFGCharacterPlayer* Player, const FVector& TraceStart, const FVector& TraceEnd);
	void OnClientVertTagToggled(const FString& ToastMessage, const FVector& BoxCenter, const FVector& BoxExtent,
	                            const FQuat& BoxRot, uint8 TagMode);
	void OnClientHudToast(const FString& ToastMessage);

	void ApplyReplicatedConfig(const CupSled::Core::FSledTuningConfig& NewConfig);

	void SetDebugDrawEnabled(bool bEnabled)
	{
		bDebugDraw = bEnabled;
	}
	bool IsDebugDrawEnabled() const
	{
		return bDebugDraw;
	}

	void RunOfflineAndAbandonedCleanupOnAuthority(bool bIncludeAbandonedCarts, double MinCartAgeSec,
	                                              int32* OutCleanedPlayers = nullptr, int32* OutCleanedCarts = nullptr);

	FString GetStatusSummary() const;

	FOnCupSledTrickEvent OnTrickEvent;

  private:
	struct FTrackedSled
	{
		uint32 SledId = 0;
		TWeakObjectPtr<AFGWheeledVehicle> Cart;
		CupSled::Core::FSledSimState LatestSimState{};
		CupSled::Core::FSledInputState LastInput{};
		CupSled::Core::FSledGroundProbe LastProbes[5]{};
		double LatestVisualBankDeg = 0.0;
		FCupSledActiveGrindTrack GrindTrack{};
		bool bWasSpaceHeld = false;
		bool bWasProxyMode = false;
		uint8 PrevVisualGrabId = 0;
		uint8 PrevVisualGrindId = 0;
		uint8 PrevVisualCartFlipId = 0;
		bool bPendingResetSimState = false;
		bool bPendingCancelWipeout = false;
		bool bFoldAnimationSkipped = false;
	};

	void EnsurePhysicsHooks();
	void ReleasePhysicsHooks();
	void EnsureNetConfigActor();
	void EnsurePlayerBridges();
	void EnsureHUDWidget();
	void ReleaseHUDWidget();
	void BroadcastCurrentConfigIfAuthority();

	void HandleActorSpawned(AActor* SpawnedActor);
	void TryRegisterCart(AFGWheeledVehicle* Cart);
	void UntrackCart(uint32 SledId, AFGWheeledVehicle* Cart, bool bWorldTearingDown);

	void HandlePhysScenePreTick(FPhysScene_Chaos* PhysScene, float DeltaTime);
	void DrainSimOutputs();
	void BuildGroundProbes(AFGWheeledVehicle* Cart, const FCollisionQueryParams& QueryParams,
	                       const FCollisionResponseParams& ResponseParams,
	                       CupSled::Core::FSledGroundProbe OutProbes[5]) const;
	void BuildVertProbe(AFGWheeledVehicle* Cart, const FTrackedSled& Entry, const FCollisionQueryParams& QueryParams,
	                    const FCollisionResponseParams& ResponseParams,
	                    CupSled::Core::FSledVertProbe& OutVertProbe) const;
	CupSled::Core::FSledInputState GatherCartInput(AFGWheeledVehicle* Cart, FTrackedSled& Entry);

	static bool IsFactoryCartActor(const AActor* Actor);
	static FString GetConfigFilePath();
	void ResolveKeybinds();
	void GatherWorldLandmarks(std::vector<CupSled::Core::FTricksitLandmarkDef>& OutLandmarks) const;
	void TickRagdollWipeouts(float DeltaTime);
	void ClearRagdollWipeoutsForPlayer(AFGCharacterPlayer* Player, AFGWheeledVehicle*& OutWipeoutCart);
	bool IsCartInActiveRagdollWipeout(const AFGWheeledVehicle* Cart) const;
	bool IsDriverInActiveRagdollWipeout(const AFGCharacterPlayer* Driver) const;
	void UpdatePlayerCheckpointsOnAuthority();
	void TickPersonalSledsOnAuthority();
	void HandleGameModeLogout(AGameModeBase* GameMode, AController* Exiting);
	void TickOfflineCleanupOnAuthority(float DeltaTime);
	void GatherActiveOnlineCharacters(const UWorld* World, TSet<const AFGCharacterPlayer*>& OutActiveChars,
	                                  TSet<const APlayerState*>& OutActivePlayerStates, int32& OutTotalPCs,
	                                  int32& OutPossessedPCs) const;
	bool DestroyFactoryCartCleanlyOnAuthority(AFGWheeledVehicle* Cart);
	bool CleanupOfflineCharacterOnAuthority(AFGCharacterPlayer* OfflineChar,
	                                        const TSet<const AFGCharacterPlayer*>& ActiveOnlineChars,
	                                        const TSet<const APlayerState*>& ActivePlayerStates);
	bool HasAnyGolfCartInInventory(const AFGCharacterPlayer* Player);
	bool HasCachedRespawnPoints(float DeltaTime);
	bool TryConsumeGolfCartFromPlayer(AFGCharacterPlayer* Player, bool& bOutIsGold, bool& bOutFromArms);
	bool ReturnGolfCartToPlayerInventory(AFGCharacterPlayer* Player, bool bIsGold, bool bPreferArms);
	void EnsureGolfCartClassesLoaded();
	void RequestRespawn(bool bSummitStart);
	void RestoreGameInputModeIfClear() const;

	struct FPersonalSledRecord
	{
		TWeakObjectPtr<AFGWheeledVehicle> Cart;
		bool bIsGold = false;
		bool bCameFromArmsSlot = false;
	};

	struct FActiveRagdollWipeout
	{
		TWeakObjectPtr<AFGWheeledVehicle> Cart;
		TWeakObjectPtr<AFGCharacterPlayer> Driver;
		FVector LastSafePos = FVector::ZeroVector;
		ECollisionResponse SavedStaticResponse = ECR_Block;
		ECollisionResponse SavedDynamicResponse = ECR_Block;
		bool bSavedCollisionResponses = false;
		float RemainingSec = 1.6f;
		bool bStandingUp = false;
		float RemountRetrySec = 0.0f;
		float RemountElapsedSec = 0.0f;
	};

	TArray<FActiveRagdollWipeout> ActiveRagdollWipeouts;

	UPROPERTY()
	TObjectPtr<UPhysicalMaterial> FrictionlessPhysMat = nullptr;

	UPROPERTY()
	TSubclassOf<AFGWheeledVehicle> CachedGolfCartClass;

	UPROPERTY()
	TSubclassOf<AFGWheeledVehicle> CachedGolfCartGoldClass;

	UPROPERTY()
	TSubclassOf<UFGItemDescriptor> CachedGolfCartDescClass;

	UPROPERTY()
	TSubclassOf<UFGItemDescriptor> CachedGolfCartGoldDescClass;

	UPROPERTY()
	TObjectPtr<ACupSledNetConfigActor> NetConfigActor = nullptr;

	UPROPERTY()
	TMap<TWeakObjectPtr<APlayerController>, TObjectPtr<ACupSledPlayerBridgeActor>> PlayerBridges;

	CupSled::Core::FSledFullProfile ActiveProfile{};
	FCupSledResolvedKeybinds ResolvedKeys{};
	CupSled::Core::FSledComboState LocalComboState{};
	CupSled::Core::FTricksitTrackerState LocalTricksitTracker{};
	TWeakObjectPtr<AFGWheeledVehicle> LocalComboCart;
	TWeakObjectPtr<ACupSledTricksitCamBuildable> TricksitEditorTarget;
	TWeakObjectPtr<ACupSledRespawnPointBuildable> RespawnEditorTarget;
	TMap<TWeakObjectPtr<AFGCharacterPlayer>, TWeakObjectPtr<ACupSledRespawnPointBuildable>> PlayerLastCheckpoints;
	TMap<TWeakObjectPtr<AFGCharacterPlayer>, FPersonalSledRecord> PersonalSleds;
	FVector2D GrabMouseAccum = FVector2D::ZeroVector;
	FVector2D FlipMouseAccum = FVector2D::ZeroVector;
	FVector2D GrindMouseAccum = FVector2D::ZeroVector;
	CupSled::Core::FSledRevertGestureState RevertGestureState{};
	int8 PendingRevertDir = 0;
	bool bLastRidingSwitchForHud = false;
	float StanceFlashTimerSec = 0.0f;
	bool bWasLocalGrabHeld = false;
	bool bWasLocalFlipHeld = false;
	bool bWasLocalGrindHeld = false;
	bool bWasToggleEditorKeyDown = false;
	bool bWasToggleControlsKeyDown = false;
	bool bWasQuickMountKeyDown = false;
	float QuickMountCooldownSec = 0.0f;
	bool bCachedHasAnyRespawnPoint = false;
	float RespawnPointCacheTimerSec = 0.0f;
	bool bWasRespawnKeyDown = false;
	bool bWasToggleGrindTagKeyDown = false;
	bool bWasToggleVertTagKeyDown = false;
	bool bRespawnKeyHeld = false;
	bool bRespawnHoldFired = false;
	float RespawnHoldSec = 0.0f;
	float GrindTagFlashTimerSec = 0.0f;
	bool bGrindTagFlashEnabled = false;
	FVector GrindTagFlashCenter = FVector::ZeroVector;
	FVector GrindTagFlashExtent = FVector::ZeroVector;
	FQuat GrindTagFlashRot = FQuat::Identity;
	float VertTagFlashTimerSec = 0.0f;
	uint8 VertTagFlashMode = 0;
	FVector VertTagFlashCenter = FVector::ZeroVector;
	FVector VertTagFlashExtent = FVector::ZeroVector;
	FQuat VertTagFlashRot = FQuat::Identity;
	bool bRevealHiddenSpots = false;

	bool bLivePreviewPose = false;
	uint8 LivePreviewTrickId = 0;
	bool bLivePreviewIsGrab = true;
	bool bLivePreviewIsCartFlip = false;
	FVector LivePreviewCartFlipAnglesDeg = FVector::ZeroVector;
	bool bLivePreviewBank = false;
	float LivePreviewBankDeg = 0.0f;
	float LivePreviewCamYawDeg = 0.0f;

	TWeakObjectPtr<AFGWheeledVehicle> LastSentCart;
	uint8 LastSentTrickId = 0;
	uint8 LastSentFlags = 0;
	int8 LastSentQuantBank = 0;
	uint8 LastSentCartFlipId = 0;
	int16 LastSentFlipPitch = 0;
	int16 LastSentFlipYaw = 0;
	int16 LastSentFlipRoll = 0;

	TMap<uint32, FTrackedSled> TrackedSleds;
	TMap<TWeakObjectPtr<AFGWheeledVehicle>, uint32> CartToIdMap;
	TArray<uint32> PendingRemovedSledIds;
	uint32 NextSledId = 1;

	struct FPendingLogoutCleanup
	{
		TWeakObjectPtr<AFGCharacterPlayer> Character;
		TWeakObjectPtr<AFGWheeledVehicle> Cart;
		float DelaySec = 0.25f;
	};

	TArray<FPendingLogoutCleanup> PendingLogoutCleanups;
	TMap<TWeakObjectPtr<AController>, TWeakObjectPtr<AFGCharacterPlayer>> ActiveControllerCharacters;
	bool bInitialRetroactiveCleanupDone = false;
	double OfflineSweepReadyElapsedSec = 0.0;
	float PeriodicOfflineSweepAccumSec = 0.0f;

	FCupSledSimCallback* SimCallback = nullptr;
	FDelegateHandle OnActorSpawnedHandle;
	FDelegateHandle OnPhysScenePreTickHandle;
	FDelegateHandle OnGameModeLogoutHandle;

	TUniquePtr<FCupSledVisualAdapter> VisualAdapter;
	TUniquePtr<FCupSledCameraAdapter> CameraAdapter;
	TUniquePtr<FCupSledAudioAdapter> AudioAdapter;
	TUniquePtr<FCupSledVanillaHudAdapter> VanillaHudAdapter;
	bool bHudDragEditMode = false;
	bool bHudPreviewSample = false;
	bool bPreviewVanillaHideInEditor = false;
	uint32 HudStyleRevision = 1;
	float LocalRagdollHudGraceSec = 0.0f;
	FString PlaytestNotesText;
	bool bPlaytestNotesDirty = false;
	float PlaytestNotesAutoSaveTimerSec = 0.0f;
	FString PlaytestNotesSaveStatus = TEXT("Ready (auto-saves on edit)");
#if !UE_SERVER
	TSharedPtr<SCupSledTrickHUD> TrickHUDWidget;
	TSharedPtr<SCupSledTricksitEditor> TricksitEditorWidget;
	TSharedPtr<SCupSledRespawnEditor> RespawnEditorWidget;
#if CUPSLED_ENABLE_LIVE_EDITOR
	TSharedPtr<SCupSledLiveEditor> LiveEditorWidget;
#endif
#endif

	bool bDebugDraw = false;
	bool bDevMenuUnlocked = false;
	bool bExternalAimMode = false;
};
