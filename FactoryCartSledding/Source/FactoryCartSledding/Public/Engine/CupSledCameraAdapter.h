#pragma once

#include "CoreMinimal.h"
#include "Core/SledTypes.h"

class AFGPlayerController;
class AFGWheeledVehicle;

/**
 * Overrides vanilla wheeled vehicle SpringArm jitter with the decoupled, horizon-locked
 * snowboard chase camera (RMB + mouse to orbit) and blocks accidental Exit / Honk during tricks.
 */
class FCupSledCameraAdapter
{
  public:
	static void AcquireHooks();
	static void ReleaseHooks();
	static bool IsModifierKeyDown(const AFGPlayerController* FGPC, const FKey& Key);

	void AccumulateLookDelta(const FVector2D& DeltaDeg);
	void RequestResetFreeLook();
	void SnapCameraBehindYaw(double YawDeg);
	void TriggerCameraPunch(float FovKickDeg, float PivotDipCm);
	void SyncControllerToLastCamera(const AFGWheeledVehicle* Cart) const;

	void UpdateLocalCamera(AFGWheeledVehicle* Cart, const CupSled::Core::FSledSimState& SimState,
	                       const CupSled::Core::FSledInputState& Input, const CupSled::Core::FSledTuningConfig& Config,
	                       float DeltaTime, float PreviewOrbitYawOffsetDeg = 0.0f);

	void RestoreDefaultCamera(AFGWheeledVehicle* Cart);
	void RestoreActiveIfNeeded();

	bool ShouldOverrideCameraForCart(const AFGWheeledVehicle* Cart) const;

	void SetLastLocalCartState(bool bSpaceHeld, bool bAirborne, bool bGrinding, bool bMenuOrUIOpen);
	bool ShouldBlockLeaveVehicle() const;
	bool ShouldBlockHonk() const;
	bool IsAirborne() const
	{
		return bLastAirborne;
	}
	bool IsGrinding() const
	{
		return bLastGrinding;
	}

	void SetExternalAimMode(bool bEnabled, float AdsZoomAlpha = 0.0f, float InAdsArmPullCm = 90.0f,
	                        float InAdsFovDeltaDeg = 14.0f);
	bool IsExternalAimMode() const
	{
		return bExternalAimMode;
	}
	FRotator GetLastAppliedArmRot() const
	{
		return LastAppliedArmRot;
	}
	FVector GetLastAppliedCameraWorldPos() const
	{
		return LastAppliedCameraWorldPos;
	}

  private:
	CupSled::Core::FSledCameraState CamState{};
	FVector2D PendingLookDeltaDeg = FVector2D::ZeroVector;
	bool bPendingResetFreeLook = false;
	bool bLastSpaceHeld = false;
	bool bLastAirborne = false;
	bool bLastGrinding = false;
	bool bLastMenuOrUIOpen = false;
	bool bExternalAimMode = false;
	float ExternalAdsZoomAlpha = 0.0f;
	float ExternalAdsArmPullCm = 90.0f;
	float ExternalAdsFovDeltaDeg = 14.0f;
	float SmoothedAimShoulderAlpha = 0.0f;
	float SmoothedAdsZoomAlpha = 0.0f;
	FVector LastAppliedCameraWorldPos = FVector::ZeroVector;
	float SavedArmLength = 0.0f;
	float SmoothedArmLength = 460.0f;
	float UserZoomArmLengthCm = 460.0f;
	float LastSyncedConfigArmLengthCm = -1.0f;
	double SavedFreeLookYawDeg = 0.0;
	double SavedFreeLookPitchDeg = 0.0;
	bool bHasSavedFreeLook = false;
	bool bRestoreFreeLookOnNextStep = false;
	float SavedFov = 90.0f;
	float PunchFovDeg = 0.0f;
	float PunchPivotDipCm = 0.0f;
	float LastPitchMinDeg = -65.0f;
	float LastPitchMaxDeg = 35.0f;
	FRotator LastAppliedArmRot = FRotator(-14.0, 0.0, 0.0);
	FVector SavedSpringArmRelLoc = FVector::ZeroVector;
	bool bHasSavedDefaults = false;
	TWeakObjectPtr<AFGWheeledVehicle> ActiveCart;
};
