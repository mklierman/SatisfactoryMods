#include "Engine/CupSledCameraAdapter.h"

#include "Camera/CameraComponent.h"
#include "CollisionShape.h"
#include "Core/SledCamera.h"
#include "CupSledLog.h"
#include "CupSledSubsystem.h"
#include "Engine/CupSledAccess.h"
#include "Engine/CupSledTricksitCamBuildable.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "FGPlayerController.h"
#include "GameFramework/SpringArmComponent.h"
#include "InputActionValue.h"
#include "InputCoreTypes.h"
#include "Patching/NativeHookManager.h"
#include "UI/FGGameUI.h"
#include "WheeledVehicles/FGWheeledVehicle.h"

#include <type_traits>

namespace
{
constexpr float kMinRearCollisionArmCm = 140.0f;

#if !UE_SERVER
int32 GCameraHookRefCount = 0;
FDelegateHandle GLookAxisHookHandle;
FDelegateHandle GUpdateCameraHookHandle;
FDelegateHandle GToggleCameraHookHandle;
FDelegateHandle GLeaveVehicleHookHandle;
FDelegateHandle GHonkHookHandle;

template <auto MemberPtr, typename THandler>
FDelegateHandle SubscribeProtectedMethod(const TCHAR* DebugName, THandler&& Handler)
{
	using CleanPtrType = std::remove_const_t<decltype(MemberPtr)>;
	HookInvoker<CleanPtrType, MemberPtr>::InstallHook(DebugName);
	return HookInvoker<CleanPtrType, MemberPtr>::AddHandlerBefore(Forward<THandler>(Handler));
}

template <auto MemberPtr> void UnsubscribeProtectedMethod(const TCHAR* DebugName, FDelegateHandle& Handle)
{
	if (Handle.IsValid())
	{
		using CleanPtrType = std::remove_const_t<decltype(MemberPtr)>;
		HookInvoker<CleanPtrType, MemberPtr>::RemoveHandler(DebugName, Handle);
		Handle.Reset();
	}
}

UCupSledSubsystem* GetSubsystemForActor(const AActor* Actor)
{
	const UWorld* World = IsValid(Actor) ? Actor->GetWorld() : nullptr;
	return IsValid(World) ? World->GetSubsystem<UCupSledSubsystem>() : nullptr;
}

bool IsCameraUIBlocking(const AFGPlayerController* FGPC, const UCupSledSubsystem* Sub)
{
	if (!IsValid(FGPC))
	{
		return true;
	}
	UFGGameUI* GameUI = FGPC->GetGameUI();
	const bool bSubBlocking = IsValid(Sub) && (Sub->IsTricksitEditorOpen() || Sub->IsRespawnEditorOpen() ||
	                                           Sub->IsLiveEditorHovered() || Sub->IsLiveEditorTakingKeyboardInput());
	const bool bLiveEditorOpen = IsValid(Sub) && Sub->IsLiveEditorOpen();
	return FGPC->IsPauseMenuOpen() || (FGPC->bShowMouseCursor && !bLiveEditorOpen) ||
	       (IsValid(GameUI) && GameUI->HasActiveInteractWidget()) || bSubBlocking;
}
#endif
} // namespace

void FCupSledCameraAdapter::AcquireHooks()
{
#if UE_SERVER
	return;
#else
	if (IsRunningDedicatedServer())
	{
		return;
	}

	++GCameraHookRefCount;
	if (GCameraHookRefCount > 1)
	{
		return;
	}

	GLookAxisHookHandle = SubscribeProtectedMethod<FCupSledVehicleAccess::Ptr_Input_LookAxis>(
	    TEXT("AFGWheeledVehicle::Input_LookAxis"),
	    [](auto& Scope, AFGWheeledVehicle* Self, const FInputActionValue& ActionValue)
	    {
		    UCupSledSubsystem* Sub = GetSubsystemForActor(Self);
		    if (!IsValid(Sub) || !Sub->IsTrackedSled(Self))
		    {
			    return;
		    }
		    FCupSledCameraAdapter* Adapter = Sub->GetCameraAdapter();
		    if (Adapter && Adapter->ShouldOverrideCameraForCart(Self))
		    {
			    const FVector2D Delta = ActionValue.Get<FVector2D>();
			    AFGPlayerController* FGPC = Cast<AFGPlayerController>(Self->GetController());
			    if (IsValid(FGPC))
			    {
				    const bool bUIBlocking = IsCameraUIBlocking(FGPC, Sub);
				    const FCupSledResolvedKeybinds& Keys = Sub->GetResolvedKeybinds();
				    const FKey OrbitKey = Keys.CameraOrbit.IsValid() ? Keys.CameraOrbit : EKeys::RightMouseButton;
				    const FKey FlipKey =
				        Keys.FlipTrickModifier.IsValid() ? Keys.FlipTrickModifier : EKeys::LeftMouseButton;
				    const FKey GrabKey = Keys.GrabModifier.IsValid() ? Keys.GrabModifier : EKeys::C;
				    const FKey GrindKey = Keys.GrindReady.IsValid() ? Keys.GrindReady : EKeys::LeftControl;
				    const bool bGrabDown = FCupSledCameraAdapter::IsModifierKeyDown(FGPC, GrabKey);
				    const bool bGrindDown = FCupSledCameraAdapter::IsModifierKeyDown(FGPC, GrindKey);
				    // Default bindings: MMB orbits chase cam; LMB+mouse flips cart; RMB+mouse grabs; Ctrl+mouse picks grind stance.
				    if (!bUIBlocking)
				    {
					    if (Adapter->IsExternalAimMode())
					    {
						    Adapter->AccumulateLookDelta(Delta);
					    }
					    else if (FGPC->IsInputKeyDown(OrbitKey))
					    {
						    Adapter->AccumulateLookDelta(Delta);
					    }
					    else if (Adapter->IsAirborne() && FGPC->IsInputKeyDown(FlipKey))
					    {
						    Sub->AccumulateFlipMouseDelta(Delta);
					    }
					    else if (!Adapter->IsAirborne() && !Adapter->IsGrinding() && FGPC->IsInputKeyDown(FlipKey))
					    {
						    Sub->AccumulateGroundRevertMouseDelta(Delta);
					    }
					    else if (Adapter->IsAirborne() && bGrabDown)
					    {
						    Sub->AccumulateGrabMouseDelta(Delta);
					    }
					    else if ((Adapter->IsAirborne() || Adapter->IsGrinding()) && bGrindDown)
					    {
						    Sub->AccumulateGrindMouseDelta(Delta);
					    }
				    }
			    }
			    Scope.Cancel();
		    }
	    });

	GUpdateCameraHookHandle = SubscribeProtectedMethod<FCupSledVehicleAccess::Ptr_UpdateCamera>(
	    TEXT("AFGVehicle::UpdateCamera"),
	    [](auto& Scope, AFGVehicle* Self, float /*DeltaTime*/)
	    {
		    AFGWheeledVehicle* Cart = Cast<AFGWheeledVehicle>(Self);
		    if (!IsValid(Cart))
		    {
			    return;
		    }
		    UCupSledSubsystem* Sub = GetSubsystemForActor(Cart);
		    if (!IsValid(Sub) || !Sub->IsTrackedSled(Cart))
		    {
			    return;
		    }
		    const FCupSledCameraAdapter* Adapter = Sub->GetCameraAdapter();
		    if (Adapter && Adapter->ShouldOverrideCameraForCart(Cart))
		    {
			    Scope.Cancel();
		    }
	    });

	GToggleCameraHookHandle = SubscribeProtectedMethod<FCupSledVehicleAccess::Ptr_Input_ToggleCamera>(
	    TEXT("AFGWheeledVehicle::Input_ToggleCamera"),
	    [](auto& Scope, AFGWheeledVehicle* Self, const FInputActionValue& /*ActionValue*/)
	    {
		    UCupSledSubsystem* Sub = GetSubsystemForActor(Self);
		    if (!IsValid(Sub) || !Sub->IsTrackedSled(Self))
		    {
			    return;
		    }
		    FCupSledCameraAdapter* Adapter = Sub->GetCameraAdapter();
		    if (Adapter && Adapter->ShouldOverrideCameraForCart(Self))
		    {
			    Adapter->RequestResetFreeLook();
			    Scope.Cancel();
		    }
	    });

	GLeaveVehicleHookHandle = SubscribeProtectedMethod<FCupSledVehicleAccess::Ptr_Input_LeaveVehicle>(
	    TEXT("AFGDriveablePawn::Input_LeaveVehicle"),
	    [](auto& Scope, AFGDriveablePawn* Self, const FInputActionValue& /*ActionValue*/)
	    {
		    AFGWheeledVehicle* Cart = Cast<AFGWheeledVehicle>(Self);
		    if (!IsValid(Cart))
		    {
			    return;
		    }
		    UCupSledSubsystem* Sub = GetSubsystemForActor(Cart);
		    if (!IsValid(Sub) || !Sub->IsTrackedSled(Cart))
		    {
			    return;
		    }
		    // E always cleanly dismounts and returns the sled to inventory (when QuickMountSled is bound to E).
		    Scope.Cancel();
		    const AFGPlayerController* FGPC = Cast<AFGPlayerController>(Cart->GetController());
		    const FKey MountKey = Sub->GetResolvedKeybinds().QuickMountSled;
		    const bool bMountIsE = !MountKey.IsValid() || MountKey == EKeys::E;
		    if (bMountIsE && IsValid(FGPC) && !IsCameraUIBlocking(FGPC, Sub))
		    {
			    Sub->RequestQuickMountOrStowSled();
		    }
	    });

	GHonkHookHandle = SubscribeProtectedMethod<FCupSledVehicleAccess::Ptr_Input_Honk>(
	    TEXT("AFGWheeledVehicle::Input_Honk"),
	    [](auto& Scope, AFGWheeledVehicle* Self, const FInputActionValue& /*ActionValue*/)
	    {
		    UCupSledSubsystem* Sub = GetSubsystemForActor(Self);
		    if (!IsValid(Sub) || !Sub->IsTrackedSled(Self))
		    {
			    return;
		    }
		    // Always silence Factory Cart siren/horn on sleds (LMB is used for grabs; siren stays off on ground too).
		    FCupSledVehicleAccess::ClearHonkStatus(Self);
		    Scope.Cancel();
	    });

	UE_LOG(LogFactoryCartSledding, Log, TEXT("Installed sled camera & trick-input hooks."));
#endif
}

void FCupSledCameraAdapter::ReleaseHooks()
{
#if UE_SERVER
	return;
#else
	if (GCameraHookRefCount <= 0)
	{
		return;
	}
	--GCameraHookRefCount;
	if (GCameraHookRefCount > 0)
	{
		return;
	}

	UnsubscribeProtectedMethod<FCupSledVehicleAccess::Ptr_Input_LookAxis>(TEXT("AFGWheeledVehicle::Input_LookAxis"),
	                                                                      GLookAxisHookHandle);
	UnsubscribeProtectedMethod<FCupSledVehicleAccess::Ptr_UpdateCamera>(TEXT("AFGVehicle::UpdateCamera"),
	                                                                    GUpdateCameraHookHandle);
	UnsubscribeProtectedMethod<FCupSledVehicleAccess::Ptr_Input_ToggleCamera>(
	    TEXT("AFGWheeledVehicle::Input_ToggleCamera"), GToggleCameraHookHandle);
	UnsubscribeProtectedMethod<FCupSledVehicleAccess::Ptr_Input_LeaveVehicle>(
	    TEXT("AFGDriveablePawn::Input_LeaveVehicle"), GLeaveVehicleHookHandle);
	UnsubscribeProtectedMethod<FCupSledVehicleAccess::Ptr_Input_Honk>(TEXT("AFGWheeledVehicle::Input_Honk"),
	                                                                  GHonkHookHandle);

	UE_LOG(LogFactoryCartSledding, Log, TEXT("Uninstalled sled camera & trick-input hooks."));
#endif
}

bool FCupSledCameraAdapter::IsModifierKeyDown(const AFGPlayerController* FGPC, const FKey& Key)
{
	if (!IsValid(FGPC) || !Key.IsValid())
	{
		return false;
	}
	if (FGPC->IsInputKeyDown(Key))
	{
		return true;
	}
	if (Key == EKeys::LeftShift || Key == EKeys::RightShift)
	{
		return FGPC->IsInputKeyDown(EKeys::LeftShift) || FGPC->IsInputKeyDown(EKeys::RightShift);
	}
	if (Key == EKeys::LeftControl || Key == EKeys::RightControl)
	{
		return FGPC->IsInputKeyDown(EKeys::LeftControl) || FGPC->IsInputKeyDown(EKeys::RightControl);
	}
	return false;
}

void FCupSledCameraAdapter::AccumulateLookDelta(const FVector2D& DeltaDeg)
{
	PendingLookDeltaDeg += DeltaDeg;
}

void FCupSledCameraAdapter::RequestResetFreeLook()
{
	bPendingResetFreeLook = true;
	SavedFreeLookYawDeg = 0.0;
	SavedFreeLookPitchDeg = 0.0;
	bHasSavedFreeLook = false;
	bRestoreFreeLookOnNextStep = false;
}

void FCupSledCameraAdapter::SnapCameraBehindYaw(double YawDeg)
{
	CamState.bInitialized = false;
	CamState.ChaseYawDeg = YawDeg;
	CamState.ChasePitchDeg = -14.0;
	CamState.FreeLookOffsetYawDeg = 0.0;
	CamState.FreeLookOffsetPitchDeg = 0.0;
	SavedFreeLookYawDeg = 0.0;
	SavedFreeLookPitchDeg = 0.0;
	bHasSavedFreeLook = false;
	bRestoreFreeLookOnNextStep = false;
	PendingLookDeltaDeg = FVector2D::ZeroVector;
	bPendingResetFreeLook = false;
}

void FCupSledCameraAdapter::TriggerCameraPunch(float FovKickDeg, float PivotDipCm)
{
	PunchFovDeg = FMath::Clamp(PunchFovDeg + FovKickDeg, -10.0f, 12.0f);
	PunchPivotDipCm = FMath::Clamp(PunchPivotDipCm + PivotDipCm, -36.0f, 36.0f);
}

void FCupSledCameraAdapter::SyncControllerToLastCamera(const AFGWheeledVehicle* Cart) const
{
#if !UE_SERVER
	if (!bHasSavedDefaults || !IsValid(Cart) || ActiveCart.Get() != Cart)
	{
		return;
	}
	if (Cart->GetController() && !Cart->IsLocallyControlled())
	{
		return;
	}
	const UWorld* World = Cart->GetWorld();
	APlayerController* LocalPC = Cast<APlayerController>(Cart->GetController());
	if (!IsValid(LocalPC) && IsValid(World))
	{
		LocalPC = World->GetFirstPlayerController();
	}
	if (IsValid(LocalPC) && LocalPC->IsLocalController())
	{
		const double SafePitch = FMath::Clamp(LastAppliedArmRot.Pitch, static_cast<double>(LastPitchMinDeg),
		                                      static_cast<double>(LastPitchMaxDeg));
		LocalPC->SetControlRotation(FRotator(SafePitch, LastAppliedArmRot.Yaw, 0.0));
	}
#endif
}

void FCupSledCameraAdapter::SetLastLocalCartState(bool bSpaceHeld, bool bAirborne, bool bGrinding, bool bMenuOrUIOpen)
{
	bLastSpaceHeld = bSpaceHeld;
	bLastAirborne = bAirborne;
	bLastGrinding = bGrinding;
	bLastMenuOrUIOpen = bMenuOrUIOpen;
}

void FCupSledCameraAdapter::SetExternalAimMode(bool bEnabled, float AdsZoomAlpha, float InAdsArmPullCm,
                                               float InAdsFovDeltaDeg)
{
	bExternalAimMode = bEnabled;
	ExternalAdsZoomAlpha = bEnabled ? FMath::Clamp(AdsZoomAlpha, 0.0f, 1.0f) : 0.0f;
	ExternalAdsArmPullCm = FMath::Clamp(InAdsArmPullCm, 0.0f, 220.0f);
	ExternalAdsFovDeltaDeg = FMath::Clamp(InAdsFovDeltaDeg, 0.0f, 35.0f);
}

bool FCupSledCameraAdapter::ShouldBlockLeaveVehicle() const
{
	return bLastSpaceHeld || bLastAirborne || bLastGrinding || bLastMenuOrUIOpen;
}

bool FCupSledCameraAdapter::ShouldBlockHonk() const
{
	return true;
}

bool FCupSledCameraAdapter::ShouldOverrideCameraForCart(const AFGWheeledVehicle* Cart) const
{
	if (IsRunningDedicatedServer() || !IsValid(Cart) || !Cart->IsLocallyControlled())
	{
		return false;
	}

	const AFGPlayerController* FGPC = Cast<AFGPlayerController>(Cart->GetController());
	if (!IsValid(FGPC))
	{
		return false;
	}

	// Keep smooth camera tracking across Pause/Interact menus (to avoid SpringArm freeze)
	// and yield cleanly only when ViewTarget switches (DemoCamLite F8) or Photo Mode is active.
	if (FGPC->GetViewTarget() != Cart || FCupSledPlayerControllerAccess::IsInPhotoMode(FGPC))
	{
		return false;
	}

	return true;
}

void FCupSledCameraAdapter::RestoreActiveIfNeeded()
{
	if (ActiveCart.IsValid() || bHasSavedDefaults)
	{
		RestoreDefaultCamera(ActiveCart.Get());
	}
}

void FCupSledCameraAdapter::UpdateLocalCamera(AFGWheeledVehicle* Cart, const CupSled::Core::FSledSimState& SimState,
                                              const CupSled::Core::FSledInputState& Input,
                                              const CupSled::Core::FSledTuningConfig& Config, float DeltaTime,
                                              float PreviewOrbitYawOffsetDeg)
{
	if (!ShouldOverrideCameraForCart(Cart))
	{
		PendingLookDeltaDeg = FVector2D::ZeroVector;
		bPendingResetFreeLook = false;
		if (ActiveCart.Get() == Cart)
		{
			RestoreDefaultCamera(Cart);
		}
		return;
	}

	USpringArmComponent* SpringArm = FCupSledVehicleAccess::GetSpringArm(Cart);
	UCameraComponent* Camera = FCupSledVehicleAccess::GetCamera(Cart);
	if (!IsValid(SpringArm) || !IsValid(Camera))
	{
		return;
	}

	if (ActiveCart.Get() != Cart)
	{
		if (ActiveCart.IsValid())
		{
			RestoreDefaultCamera(ActiveCart.Get());
		}
		ActiveCart = Cart;
		CamState = CupSled::Core::FSledCameraState{};
		bRestoreFreeLookOnNextStep = bHasSavedFreeLook;
		bHasSavedDefaults = true;
		SavedArmLength = SpringArm->TargetArmLength;
		SmoothedArmLength = FMath::Clamp(
		    (LastSyncedConfigArmLengthCm >= 0.0f) ? UserZoomArmLengthCm : static_cast<float>(Config.CameraArmLengthCm),
		    180.0f, 1100.0f);
		SavedSpringArmRelLoc = SpringArm->GetRelativeLocation();
		SavedFov = Camera->FieldOfView;
	}

	const float ConfigArmCm = static_cast<float>(Config.CameraArmLengthCm);
	if (LastSyncedConfigArmLengthCm < 0.0f || !FMath::IsNearlyEqual(LastSyncedConfigArmLengthCm, ConfigArmCm, 0.5f))
	{
		UserZoomArmLengthCm = FMath::Clamp(ConfigArmCm, 180.0f, 1100.0f);
		LastSyncedConfigArmLengthCm = ConfigArmCm;
	}

#if !UE_SERVER
	if (const AFGPlayerController* FGPC = Cast<AFGPlayerController>(Cart->GetController()); IsValid(FGPC))
	{
		const UCupSledSubsystem* Sub = GetSubsystemForActor(Cart);
		if (!IsCameraUIBlocking(FGPC, Sub))
		{
			float WheelSteps = 0.0f;
			const float WheelAxis = FGPC->GetInputAnalogKeyState(EKeys::MouseWheelAxis);
			if (!FMath::IsNearlyZero(WheelAxis))
			{
				WheelSteps = WheelAxis;
			}
			else
			{
				if (FGPC->WasInputKeyJustPressed(EKeys::MouseScrollUp))
				{
					WheelSteps += 1.0f;
				}
				if (FGPC->WasInputKeyJustPressed(EKeys::MouseScrollDown))
				{
					WheelSteps -= 1.0f;
				}
			}
			if (!FMath::IsNearlyZero(WheelSteps))
			{
				UserZoomArmLengthCm = FMath::Clamp(UserZoomArmLengthCm - WheelSteps * 38.0f, 180.0f, 1100.0f);
			}
		}
	}
#endif

	SpringArm->SetComponentTickEnabled(false);
	SpringArm->SetUsingAbsoluteLocation(true);
	SpringArm->SetUsingAbsoluteRotation(true);
	SpringArm->bInheritPitch = false;
	SpringArm->bInheritRoll = false;
	SpringArm->bInheritYaw = false;
	SpringArm->bUsePawnControlRotation = false;
	SpringArm->bEnableCameraLag = false;
	SpringArm->bEnableCameraRotationLag = false;
	// Disable stock SpringArm line-trace so objects strictly between pioneer and camera never slam the boom in.
	SpringArm->bDoCollisionTest = false;
	SpringArm->ProbeSize = 14.0f;
	Camera->bUsePawnControlRotation = false;
	Camera->SetRelativeLocationAndRotation(FVector::ZeroVector, FRotator::ZeroRotator);
	FCupSledVehicleAccess::SetCameraLocked(Cart, false);

	const FVector Pos = Cart->GetActorLocation();
	const FQuat Rot = Cart->GetActorQuat();
	const FVector Vel = Cart->GetVelocity();

	CupSled::Core::FSledCameraInput CamIn;
	CamIn.SledPosition = {Pos.X, Pos.Y, Pos.Z};
	CamIn.SledRotation = {Rot.X, Rot.Y, Rot.Z, Rot.W};
	CamIn.SledVelocityCmPerSec = {Vel.X, Vel.Y, Vel.Z};
	CamIn.bIsAirborne = SimState.bEffectivelyAirborne;
	CamIn.bIsGrinding = SimState.bIsGrinding;
	CamIn.bInVertMode = SimState.bOnVertRamp || SimState.bInVertAir;
	CamIn.bSpaceHeld = Input.bSpaceHeld || Input.bBarrelRollHeld;
	CamIn.bAirTrickCameraLock = !bExternalAimMode && (Input.bSpaceHeld || Input.bBarrelRollHeld) &&
	                            (SimState.bEffectivelyAirborne || SimState.bIsGrinding);
	CamIn.bRidingSwitch = SimState.bRidingSwitch;
	CamIn.LookDeltaYawDeg = PendingLookDeltaDeg.X;
	CamIn.LookDeltaPitchDeg = PendingLookDeltaDeg.Y;
	CamIn.bResetFreeLook = bPendingResetFreeLook;

	PendingLookDeltaDeg = FVector2D::ZeroVector;
	bPendingResetFreeLook = false;

	const CupSled::Core::FSledCameraOutput CamOut =
	    CupSled::Core::StepSledCamera(CamIn, Config, static_cast<double>(DeltaTime), CamState);

	double EffectiveArmYawDeg = CamOut.ArmYawDeg;
	double EffectiveArmPitchDeg = CamOut.ArmPitchDeg;
	if (bRestoreFreeLookOnNextStep)
	{
		CamState.FreeLookOffsetYawDeg = SavedFreeLookYawDeg;
		CamState.FreeLookOffsetPitchDeg = SavedFreeLookPitchDeg;
		EffectiveArmYawDeg = FMath::UnwindDegrees(CamState.ChaseYawDeg + CamState.FreeLookOffsetYawDeg);
		EffectiveArmPitchDeg = FMath::Clamp(CamState.ChasePitchDeg + CamState.FreeLookOffsetPitchDeg, -75.0, 45.0);
		bRestoreFreeLookOnNextStep = false;
	}
	if (CamState.bInitialized)
	{
		SavedFreeLookYawDeg = CamState.FreeLookOffsetYawDeg;
		SavedFreeLookPitchDeg = CamState.FreeLookOffsetPitchDeg;
		bHasSavedFreeLook = true;
	}

	const float SafeDt = FMath::Max(DeltaTime, 0.0f);
	PunchFovDeg = FMath::FInterpTo(PunchFovDeg, 0.0f, SafeDt, 11.0f);
	PunchPivotDipCm = FMath::FInterpTo(PunchPivotDipCm, 0.0f, SafeDt, 12.0f);
	SmoothedAimShoulderAlpha =
	    FMath::FInterpTo(SmoothedAimShoulderAlpha, bExternalAimMode ? 1.0f : 0.0f, SafeDt, 12.0f);
	SmoothedAdsZoomAlpha = FMath::FInterpTo(
	    SmoothedAdsZoomAlpha, bExternalAimMode ? FMath::Clamp(ExternalAdsZoomAlpha, 0.0f, 1.0f) : 0.0f, SafeDt, 14.0f);

	const FRotator ArmRot(EffectiveArmPitchDeg, EffectiveArmYawDeg + static_cast<double>(PreviewOrbitYawOffsetDeg),
	                      0.0);
	const FVector AimRightVec = FVector::CrossProduct(FVector::UpVector, ArmRot.Vector()).GetSafeNormal();
	const FVector DesiredPivotWorld(
	    CamOut.PivotWorldPosition.X + AimRightVec.X * (42.0 * static_cast<double>(SmoothedAimShoulderAlpha)),
	    CamOut.PivotWorldPosition.Y + AimRightVec.Y * (42.0 * static_cast<double>(SmoothedAimShoulderAlpha)),
	    CamOut.PivotWorldPosition.Z + static_cast<double>(PunchPivotDipCm));
	LastAppliedArmRot = ArmRot;
	LastPitchMinDeg = static_cast<float>(Config.CameraFreeLookPitchMinDeg);
	LastPitchMaxDeg = static_cast<float>(Config.CameraFreeLookPitchMaxDeg);
	const float SpeedArmDeltaCm = static_cast<float>(CamOut.ArmLengthCm - Config.CameraArmLengthCm);
	const float ZoomedArmLength = FMath::Clamp(
	    UserZoomArmLengthCm + SpeedArmDeltaCm - (ExternalAdsArmPullCm * SmoothedAdsZoomAlpha), 180.0f, 1100.0f);
	const float DesiredArmLength = FMath::Max(kMinRearCollisionArmCm, ZoomedArmLength);
	float TargetArmLength = DesiredArmLength;

	// Rear-only collision check: only pull camera forward when world geometry directly overlaps/blocks
	// the camera position itself (behind the camera), ignoring anything strictly between camera and pioneer.
	if (const UWorld* World = Cart->GetWorld(); IsValid(World))
	{
		const FVector ArmBackDir = -ArmRot.Vector();
		FCollisionQueryParams CamQuery(SCENE_QUERY_STAT(CupSledCamRearCollision), false);
		CamQuery.AddIgnoredActor(Cart);
		if (const AActor* Driver = Cast<AActor>(Cart->GetDriver()))
		{
			CamQuery.AddIgnoredActor(Driver);
		}
		for (TActorIterator<ACupSledTricksitCamBuildable> CamIt(World); CamIt; ++CamIt)
		{
			CamQuery.AddIgnoredActor(*CamIt);
		}

		const FCollisionShape ProbeSphere = FCollisionShape::MakeSphere(22.0f);
		const FVector FullCamPos = DesiredPivotWorld + ArmBackDir * static_cast<double>(DesiredArmLength);
		if (World->OverlapBlockingTestByChannel(FullCamPos, FQuat::Identity, ECC_Camera, ProbeSphere, CamQuery))
		{
			float ClearDist = kMinRearCollisionArmCm;
			for (float ProbeDist = DesiredArmLength - 20.0f; ProbeDist >= kMinRearCollisionArmCm; ProbeDist -= 20.0f)
			{
				const FVector TestPos = DesiredPivotWorld + ArmBackDir * static_cast<double>(ProbeDist);
				if (!World->OverlapBlockingTestByChannel(TestPos, FQuat::Identity, ECC_Camera, ProbeSphere, CamQuery))
				{
					ClearDist = FMath::Max(kMinRearCollisionArmCm, ProbeDist - 14.0f);
					break;
				}
			}
			TargetArmLength = ClearDist;
		}
	}

	const float InterpSpeed = (TargetArmLength < SmoothedArmLength) ? 22.0f : 8.0f;
	SmoothedArmLength = FMath::FInterpTo(SmoothedArmLength, TargetArmLength, SafeDt, InterpSpeed);

	SpringArm->SetWorldLocation(DesiredPivotWorld);
	SpringArm->SetWorldRotation(ArmRot);
	SpringArm->TargetArmLength = SmoothedArmLength;
	Camera->SetFieldOfView(
	    FMath::Clamp(static_cast<float>(CamOut.FovDeg) + PunchFovDeg - (ExternalAdsFovDeltaDeg * SmoothedAdsZoomAlpha),
	                 50.0f, 145.0f));
	// Re-evaluate spring arm child camera transform before UpdateCameraManager reads it this frame.
	SpringArm->TickComponent(DeltaTime, ELevelTick::LEVELTICK_All, nullptr);
	LastAppliedCameraWorldPos = Camera->GetComponentLocation();
}

void FCupSledCameraAdapter::RestoreDefaultCamera(AFGWheeledVehicle* Cart)
{
	if (ActiveCart.Get() != Cart)
	{
		return;
	}

	if (IsValid(Cart) && bHasSavedDefaults)
	{
		// Keep player camera angle aligned smoothly on exit/wipeout instead of snapping to a stale pre-ride yaw.
		SyncControllerToLastCamera(Cart);
		if (USpringArmComponent* SpringArm = FCupSledVehicleAccess::GetSpringArm(Cart); IsValid(SpringArm))
		{
			SpringArm->SetUsingAbsoluteLocation(false);
			SpringArm->SetUsingAbsoluteRotation(false);
			SpringArm->bInheritPitch = true;
			SpringArm->bInheritRoll = true;
			SpringArm->bInheritYaw = true;
			SpringArm->TargetArmLength = SavedArmLength;
			SpringArm->SetRelativeLocation(SavedSpringArmRelLoc);
			SpringArm->SetRelativeRotation(FRotator::ZeroRotator);
			SpringArm->SetComponentTickEnabled(true);
		}
		if (UCameraComponent* Camera = FCupSledVehicleAccess::GetCamera(Cart); IsValid(Camera))
		{
			Camera->SetFieldOfView(SavedFov);
		}
	}

	PunchFovDeg = 0.0f;
	PunchPivotDipCm = 0.0f;
	bExternalAimMode = false;
	ExternalAdsZoomAlpha = 0.0f;
	SmoothedAimShoulderAlpha = 0.0f;
	SmoothedAdsZoomAlpha = 0.0f;

	if (ActiveCart.Get() == Cart)
	{
		if (CamState.bInitialized)
		{
			SavedFreeLookYawDeg = CamState.FreeLookOffsetYawDeg;
			SavedFreeLookPitchDeg = CamState.FreeLookOffsetPitchDeg;
			bHasSavedFreeLook = true;
		}
		ActiveCart.Reset();
		CamState = CupSled::Core::FSledCameraState{};
		bRestoreFreeLookOnNextStep = false;
		bHasSavedDefaults = false;
	}
}
