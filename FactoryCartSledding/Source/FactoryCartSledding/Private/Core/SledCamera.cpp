#include "Core/SledCamera.h"
#include "Core/SledMath.h"

#include <algorithm>
#include <cmath>

namespace CupSled::Core
{

FSledCameraOutput StepSledCamera(const FSledCameraInput& RawInput, const FSledTuningConfig& RawConfig, double RawDt,
                                 FSledCameraState& InOutState)
{
	FSledTuningConfig Config = RawConfig;
	Config.ClampAndSanitize();

	const double Dt = ClampValue(RawDt, 0.0, 0.25);

	FSledCameraInput Input = RawInput;
	if (!IsFiniteVec(Input.SledPosition))
	{
		Input.SledPosition = {};
	}
	if (!IsFiniteQuat(Input.SledRotation))
	{
		Input.SledRotation = {0.0, 0.0, 0.0, 1.0};
	}
	Input.SledRotation = QuatNormalize(Input.SledRotation);
	if (!IsFiniteVec(Input.SledVelocityCmPerSec))
	{
		Input.SledVelocityCmPerSec = {};
	}
	if (!std::isfinite(Input.LookDeltaYawDeg))
	{
		Input.LookDeltaYawDeg = 0.0;
	}
	if (!std::isfinite(Input.LookDeltaPitchDeg))
	{
		Input.LookDeltaPitchDeg = 0.0;
	}

	const DVec3 TargetPivot = Add(Input.SledPosition, {0.0, 0.0, Config.CameraPivotHeightCm});

	DVec3 BoardFwd, BoardRight, BoardUp;
	QuatToBasis(Input.SledRotation, BoardFwd, BoardRight, BoardUp);

	const double FwdHorizLen = std::hypot(BoardFwd.X, BoardFwd.Y);
	const double BoardYawDeg = (FwdHorizLen > 0.15) ? (std::atan2(BoardFwd.Y, BoardFwd.X) * kRadToDeg)
	                                                : (InOutState.bInitialized ? InOutState.ChaseYawDeg : 0.0);

	const double SpeedHoriz = std::hypot(Input.SledVelocityCmPerSec.X, Input.SledVelocityCmPerSec.Y);
	const double TotalSpeed = Length(Input.SledVelocityCmPerSec);

	double TargetChaseYaw = Input.bRidingSwitch ? WrapAngleDeg180(BoardYawDeg + 180.0) : BoardYawDeg;
	if (SpeedHoriz > Config.CameraMinVelTrackSpeedCmPerSec)
	{
		const DVec3 VelHorizDir{Input.SledVelocityCmPerSec.X / SpeedHoriz, Input.SledVelocityCmPerSec.Y / SpeedHoriz,
		                        0.0};
		const DVec3 BoardHorizDir =
		    (FwdHorizLen > 0.15) ? DVec3{BoardFwd.X / FwdHorizLen, BoardFwd.Y / FwdHorizLen, 0.0} : VelHorizDir;

		const double FwdDotVel = Dot(VelHorizDir, BoardHorizDir);
		const bool bDeliberateReverse =
		    !Input.bRidingSwitch && (FwdDotVel < -0.25) && (SpeedHoriz <= Config.ReverseMaxSpeedCmPerSec + 80.0);
		if (!bDeliberateReverse)
		{
			// Follow momentum in both regular and switch stance so Reverts or landing 180 backwards never snap the camera.
			const double StanceBaseYaw =
			    (Input.bRidingSwitch || FwdDotVel < -0.25) ? WrapAngleDeg180(BoardYawDeg + 180.0) : BoardYawDeg;
			const double VelYawDeg = std::atan2(VelHorizDir.Y, VelHorizDir.X) * kRadToDeg;
			const double Span =
			    std::max(1.0, Config.CameraFullVelTrackSpeedCmPerSec - Config.CameraMinVelTrackSpeedCmPerSec);
			const double W = ClampValue((SpeedHoriz - Config.CameraMinVelTrackSpeedCmPerSec) / Span, 0.0, 1.0);
			const double Delta = WrapAngleDeg180(VelYawDeg - StanceBaseYaw);
			TargetChaseYaw = WrapAngleDeg180(StanceBaseYaw + Delta * W);
		}
	}

	double SlopeLookPitchDeg = 0.0;
	if (Input.bInVertMode && InOutState.bInitialized)
	{
		TargetChaseYaw = InOutState.ChaseYawDeg;
		SlopeLookPitchDeg = ClampValue(-std::max(0.0, Input.SledVelocityCmPerSec.Z) * 0.012, -20.0, 0.0);
	}
	else if (TotalSpeed > 300.0)
	{
		const double VelPitchDeg = std::atan2(Input.SledVelocityCmPerSec.Z, std::max(SpeedHoriz, 50.0)) * kRadToDeg;
		SlopeLookPitchDeg = ClampValue(VelPitchDeg * 0.35, -18.0, 12.0);
	}
	const double TargetChasePitch = ClampValue(Config.CameraDefaultPitchDeg + SlopeLookPitchDeg, -55.0, 20.0);

	if (!InOutState.bInitialized)
	{
		InOutState.bInitialized = true;
		InOutState.SmoothedPivotPos = TargetPivot;
		InOutState.ChaseYawDeg = WrapAngleDeg180(TargetChaseYaw);
		InOutState.ChasePitchDeg = TargetChasePitch;
		InOutState.FreeLookOffsetYawDeg = 0.0;
		InOutState.FreeLookOffsetPitchDeg = 0.0;
		InOutState.TimeSinceLookInputSec = Config.CameraFreeLookRecenterDelaySec;
		InOutState.CurrentFovDeg = Config.CameraBaseFovDeg;
		InOutState.bWasTrickLocked = false;
	}
	else
	{
		InOutState.SmoothedPivotPos = DampVec3(InOutState.SmoothedPivotPos, TargetPivot, Dt, Config.CameraPosLagTauSec);

		const bool bTrickLock = Input.bAirTrickCameraLock;
		if (!bTrickLock)
		{
			const double YawTau = InOutState.bWasTrickLocked
			                          ? std::max(Config.CameraFollowYawTauSec, Config.CameraAirTrickReacquireTauSec)
			                          : Config.CameraFollowYawTauSec;
			const double PitchTau = InOutState.bWasTrickLocked
			                            ? std::max(Config.CameraFollowPitchTauSec, Config.CameraAirTrickReacquireTauSec)
			                            : Config.CameraFollowPitchTauSec;
			InOutState.ChaseYawDeg = DampAngleDeg(InOutState.ChaseYawDeg, TargetChaseYaw, Dt, YawTau);
			InOutState.ChasePitchDeg = DampScalar(InOutState.ChasePitchDeg, TargetChasePitch, Dt, PitchTau);
		}
		InOutState.bWasTrickLocked = bTrickLock;

		if (Input.bResetFreeLook)
		{
			InOutState.FreeLookOffsetYawDeg = 0.0;
			InOutState.FreeLookOffsetPitchDeg = 0.0;
			InOutState.TimeSinceLookInputSec = Config.CameraFreeLookRecenterDelaySec;
		}
		else if (std::fabs(Input.LookDeltaYawDeg) > 1e-4 || std::fabs(Input.LookDeltaPitchDeg) > 1e-4)
		{
			InOutState.FreeLookOffsetYawDeg = WrapAngleDeg180(InOutState.FreeLookOffsetYawDeg + Input.LookDeltaYawDeg);
			InOutState.FreeLookOffsetPitchDeg =
			    ClampValue(InOutState.FreeLookOffsetPitchDeg + Input.LookDeltaPitchDeg,
			               Config.CameraFreeLookPitchMinDeg, Config.CameraFreeLookPitchMaxDeg);
			InOutState.TimeSinceLookInputSec = 0.0;
		}
		else
		{
			InOutState.TimeSinceLookInputSec += Dt;
			if (Config.bCameraAutoRecenter &&
			    InOutState.TimeSinceLookInputSec >= Config.CameraFreeLookRecenterDelaySec && SpeedHoriz > 100.0)
			{
				InOutState.FreeLookOffsetYawDeg =
				    DampAngleDeg(InOutState.FreeLookOffsetYawDeg, 0.0, Dt, Config.CameraFreeLookRecenterTauSec);
				InOutState.FreeLookOffsetPitchDeg =
				    DampScalar(InOutState.FreeLookOffsetPitchDeg, 0.0, Dt, Config.CameraFreeLookRecenterTauSec);
			}
		}

		const double SpeedRatio = ClampValue(TotalSpeed / Config.CameraFovMaxSpeedCmPerSec, 0.0, 1.0);
		const double TargetFov = Config.CameraBaseFovDeg + Config.CameraMaxFovBonusDeg * SpeedRatio;
		InOutState.CurrentFovDeg = DampScalar(InOutState.CurrentFovDeg, TargetFov, Dt, 0.25);
	}

	FSledCameraOutput Out;
	Out.PivotWorldPosition = InOutState.SmoothedPivotPos;
	Out.ArmYawDeg = WrapAngleDeg180(InOutState.ChaseYawDeg + InOutState.FreeLookOffsetYawDeg);
	Out.ArmPitchDeg = ClampValue(InOutState.ChasePitchDeg + InOutState.FreeLookOffsetPitchDeg, -75.0, 45.0);
	Out.ArmRollDeg = 0.0;
	Out.FovDeg = ClampValue(InOutState.CurrentFovDeg, 60.0, 140.0);
	Out.ArmLengthCm = Config.CameraArmLengthCm;
	return Out;
}

} // namespace CupSled::Core
