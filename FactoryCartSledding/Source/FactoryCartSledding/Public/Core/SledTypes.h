// Contract:
// Owns: Pure ISO C++20 value types, tuning config, probe/input/output/trick/camera structs for FactoryCartSledding.
// Inputs: Plain numbers/POD structs from simulation hosts and JSON configuration.
// Outputs: Validated FSledTuningConfig and deterministic state/telemetry structs.
// Invariants: Zero UE headers, zero Windows headers, zero UE/Win macro collisions; ClampAndSanitize guarantees finite positive bounds.
// Dependencies: C++20 stdlib (<algorithm>, <cmath>, <cstdint>, <vector>).

#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace CupSled::Core
{

struct DVec3
{
	double X = 0.0;
	double Y = 0.0;
	double Z = 0.0;
};

struct DQuat
{
	double X = 0.0;
	double Y = 0.0;
	double Z = 0.0;
	double W = 1.0;
};

enum class EGrindSurfaceKind : uint8_t
{
	None = 0,
	RailroadTrack,
	Pipeline,
	Hypertube,
	ConveyorBelt,
	Beam
};

enum class ELandingQuality : uint8_t
{
	None = 0,
	Clean,
	Sketchy,
	Bail
};

enum class ETrickEventType : uint8_t
{
	AirborneStart = 0,
	FlipMilestone,
	GrindStart,
	GrindEnd,
	Landed,
	Bailed,
	OlliePop,
	CartFlipCaught,
	Revert
};

struct FSledTuningConfig
{
	int32_t SchemaVersion = 1;

	// Downhill & glide (tuned profile: always-on Blade Carve, fast downhill, clean flat push)
	double MaxSpeedCmPerSec = 8888.88889;
	double GlideFrictionCoeff = 0.008;
	double AeroDragCoeff = 0.000020;
	double TuckDragScale = 0.56;
	double DownhillSlopeBoost = 2.15;
	double FlatPushAccelCmPerSec2 = 1350.0;
	double FlatPushMaxSpeedCmPerSec = 3000.0;
	double EdgeBrakeDecelCmPerSec2 = 4050.0;
	double ReverseAccelCmPerSec2 = 480.0;
	double ReverseMaxSpeedCmPerSec = 550.0;
	double UnoccupiedParkDrag = 8.0;

	// SSX / Steep snowboard carving & Always-On Blade Carve
	double EdgeRiseRate = 6.5;
	double EdgeFallRate = 7.5;
	double CarveLateralGripPeakCmPerSec2 = 3800.0;
	double CarveSlipPeakRad = 0.28;
	double DriftResidualRatio = 0.58;
	double CarveVelocityRedirectRate = 0.80;
	double CarveYawRateRadPerSec = 2.35;
	double YawVelocityDamping = 9.0;
	double VelocityAlignTorque = 2.2;
	double VisualCarveBankMaxDeg = 4.0;
	double BladeDragScale = 0.33;
	double BladeSlopeBoostBonus = 0.70;
	double BladeVisualBankMaxDeg = 15.0;
	double BladeEdgeMinThreshold = 0.22;
	double BladeSustainSec = 0.70;
	double BladeCarveTurnBonus = 1.18;

	// Bump-proof foundation/beam/pillar suspension + ground stickiness + quarter-pipe vert transitions
	double RestHeightCm = 40.0;
	double ProbeLengthCm = 96.0;
	double ProbeSphereRadiusCm = 24.0;
	double SpringStiffness = 78.0;
	double SpringDamping = 14.5;
	double BumpStopThreshold = 0.55;
	double BumpStopMultiplier = 2.4;
	double NoseRockerBoost = 1.25;
	double GroundAttitudeStiffness = 38.0;
	double GroundAttitudeDamping = 9.5;
	double MaxDriveableSlopeCos = 0.35;
	double GroundStickiness = 0.65;
	bool bEnableVertRampSnap = true;
	double VertRampSnapStrength = 1.0;
	double LeanPumpStrength = 1.0;
	double LeanAirStompAccelCmPerSec2 = 1350.0;
	double LeanSlopeBoostBonus = 0.28;

	// Ollie & air controls (Space + W/S pitch, Space + A/D yaw, R barrel roll, LMB cart flip, RMB grab, Shift lean/stomp)
	double OllieUpVelCmPerSec = 650.0;
	double OllieCooldownSec = 0.35;
	double AirDebounceSec = 0.08;
	double CoyoteTimeSec = 0.12;
	double AirPitchAccelRad = 14.5;
	double AirRollAccelRad = 16.0;
	double AirYawAccelRad = 12.5;
	double AirMaxAngSpeedRad = 5.8;
	double AirReleaseDamping = 10.5;
	double AirAutoLevelStiffness = 14.0;
	double AirAutoLevelDamping = 6.2;
	double SelfRightUpVelCmPerSec = 380.0;
	double SelfRightTorqueAccel = 15.0;
	double TrickMinCommitSec = 0.40;
	double TrickSwapCooldownSec = 0.32;
	double TrickPoseBlendInSec = 0.24;
	double SwitchTrickBonusMultiplier = 1.25;
	bool bCarrySledVisualOnFoot = true;
	bool bEnableFlipCatchMechanic = true;
	double FlipCatchToleranceDeg = 55.0;

	// Decoupled chase camera
	double CameraArmLengthCm = 460.0;
	double CameraPivotHeightCm = 115.0;
	double CameraDefaultPitchDeg = -10.0;
	double CameraFollowYawTauSec = 0.66;
	double CameraFollowPitchTauSec = 0.29;
	double CameraPosLagTauSec = 0.045;
	double CameraMinVelTrackSpeedCmPerSec = 150.0;
	double CameraFullVelTrackSpeedCmPerSec = 1010.0;
	bool bCameraAutoRecenter = false;
	double CameraFreeLookRecenterDelaySec = 2.2;
	double CameraFreeLookRecenterTauSec = 0.45;
	double CameraFreeLookPitchMinDeg = -65.0;
	double CameraFreeLookPitchMaxDeg = 35.0;
	double CameraBaseFovDeg = 90.0;
	double CameraMaxFovBonusDeg = 28.5;
	double CameraFovMaxSpeedCmPerSec = 3733.33333;
	double CameraAirTrickReacquireTauSec = 0.64;

	// Reliable spline grinding (Hold Ctrl to grind + mouse direction stance; release Ctrl for light hop)
	bool bEnableGrindTestMode = true;
	double GrindCaptureRadiusCm = 260.0;
	double GrindHeightOffsetCm = 42.0;
	double RailroadGrindClearanceCm = 28.0;
	double GrindMinEntrySpeedCmPerSec = 170.0;
	double GrindStallSpeedCmPerSec = 10.0;
	double GrindFrictionDecelCmPerSec2 = 55.0;
	double GrindFlatFrictionDecelCmPerSec2 = 260.0;
	double GrindDownhillBoost = 1.2;
	double GrindOllieUpVelCmPerSec = 580.0;
	double GrindOllieSideVelCmPerSec = 260.0;
	double GrindReleaseHopUpVelCmPerSec = 340.0;
	double GrindReenterCooldownSec = 0.45;
	double GrindPositionStiffness = 52.0;
	double GrindLeanMaxDeg = 18.0;
	bool bEnableGrindBalanceMeter = false;
	double GrindBalanceDifficulty = 1.0;
	bool bShowGrindTagOutlines = false;

	// Wipeout, Combo & Audio
	double WipeoutDurationSec = 1.6;
	double ComboGraceSec = 2.25;
	bool bEnableTrickAudio = true;
	double SfxVolume = 0.75;
	bool bEnableLandingSfx = true;
	bool bEnableWipeoutSfx = true;
	bool bEnableGrindSfx = true;

	void ClampAndSanitize()
	{
		auto San = [](double& Val, double Fallback, double Lo, double Hi)
		{
			if (!std::isfinite(Val))
			{
				Val = Fallback;
			}
			Val = std::clamp(Val, Lo, Hi);
		};

		SchemaVersion = 1;

		San(MaxSpeedCmPerSec, 8888.88889, 500.0, 15000.0);
		San(GlideFrictionCoeff, 0.008, 0.0, 0.5);
		San(AeroDragCoeff, 0.000020, 0.0, 0.01);
		San(TuckDragScale, 0.56, 0.1, 1.0);
		San(DownhillSlopeBoost, 2.15, 0.5, 4.0);
		San(FlatPushAccelCmPerSec2, 1350.0, 0.0, 5000.0);
		San(FlatPushMaxSpeedCmPerSec, 3000.0, 100.0, 5000.0);
		San(EdgeBrakeDecelCmPerSec2, 4050.0, 100.0, 8000.0);
		San(ReverseAccelCmPerSec2, 480.0, 0.0, 3000.0);
		San(ReverseMaxSpeedCmPerSec, 550.0, 50.0, 2000.0);
		San(UnoccupiedParkDrag, 8.0, 0.5, 40.0);

		San(EdgeRiseRate, 6.5, 0.5, 30.0);
		San(EdgeFallRate, 7.5, 0.5, 30.0);
		San(CarveLateralGripPeakCmPerSec2, 3800.0, 50.0, 15000.0);
		San(CarveSlipPeakRad, 0.28, 0.05, 1.4);
		San(DriftResidualRatio, 0.58, 0.05, 1.0);
		San(CarveVelocityRedirectRate, 0.80, 0.0, 0.95);
		San(CarveYawRateRadPerSec, 2.35, 0.2, 8.0);
		San(YawVelocityDamping, 9.0, 0.2, 25.0);
		San(VelocityAlignTorque, 2.2, 0.0, 20.0);
		San(VisualCarveBankMaxDeg, 4.0, 0.0, 45.0);
		San(BladeDragScale, 0.33, 0.1, 1.0);
		San(BladeSlopeBoostBonus, 0.70, 0.0, 2.0);
		San(BladeVisualBankMaxDeg, 15.0, 10.0, 68.0);
		San(BladeEdgeMinThreshold, 0.22, 0.05, 0.8);
		San(BladeSustainSec, 0.70, 0.05, 2.5);
		San(BladeCarveTurnBonus, 1.18, 1.0, 1.8);

		San(RestHeightCm, 40.0, 15.0, 120.0);
		San(ProbeLengthCm, 96.0, 30.0, 220.0);
		San(ProbeSphereRadiusCm, 24.0, 4.0, 45.0);
		San(SpringStiffness, 78.0, 5.0, 200.0);
		San(SpringDamping, 14.5, 0.5, 60.0);
		San(BumpStopThreshold, 0.55, 0.2, 0.98);
		San(BumpStopMultiplier, 2.4, 1.0, 8.0);
		San(NoseRockerBoost, 1.25, 1.0, 4.0);
		San(GroundAttitudeStiffness, 38.0, 2.0, 120.0);
		San(GroundAttitudeDamping, 9.5, 0.5, 40.0);
		San(MaxDriveableSlopeCos, 0.35, 0.05, 0.9);
		San(GroundStickiness, 0.65, 0.0, 1.5);
		San(VertRampSnapStrength, 1.0, 0.0, 2.0);
		San(LeanPumpStrength, 1.0, 0.0, 2.5);
		San(LeanAirStompAccelCmPerSec2, 1350.0, 0.0, 3500.0);
		San(LeanSlopeBoostBonus, 0.28, 0.0, 1.2);

		San(OllieUpVelCmPerSec, 650.0, 0.0, 2000.0);
		San(OllieCooldownSec, 0.35, 0.05, 2.0);
		San(AirDebounceSec, 0.08, 0.0, 0.5);
		San(CoyoteTimeSec, 0.12, 0.0, 0.5);
		San(AirPitchAccelRad, 14.5, 1.0, 60.0);
		San(AirRollAccelRad, 16.0, 1.0, 60.0);
		San(AirYawAccelRad, 12.5, 1.0, 60.0);
		San(AirMaxAngSpeedRad, 5.8, 1.0, 25.0);
		San(AirReleaseDamping, 10.5, 0.2, 30.0);
		San(AirAutoLevelStiffness, 14.0, 0.0, 60.0);
		San(AirAutoLevelDamping, 6.2, 0.2, 30.0);
		San(SelfRightUpVelCmPerSec, 380.0, 50.0, 1200.0);
		San(SelfRightTorqueAccel, 15.0, 1.0, 60.0);
		San(TrickMinCommitSec, 0.40, 0.0, 1.0);
		San(TrickSwapCooldownSec, 0.32, 0.0, 0.8);
		San(TrickPoseBlendInSec, 0.24, 0.05, 0.60);
		San(SwitchTrickBonusMultiplier, 1.25, 1.0, 2.5);
		San(FlipCatchToleranceDeg, 55.0, 20.0, 90.0);

		San(CameraArmLengthCm, 460.0, 150.0, 1200.0);
		San(CameraPivotHeightCm, 115.0, 20.0, 300.0);
		San(CameraDefaultPitchDeg, -10.0, -45.0, 15.0);
		San(CameraFollowYawTauSec, 0.66, 0.01, 2.0);
		San(CameraFollowPitchTauSec, 0.29, 0.01, 2.0);
		San(CameraPosLagTauSec, 0.045, 0.001, 0.5);
		San(CameraMinVelTrackSpeedCmPerSec, 150.0, 20.0, 2000.0);
		San(CameraFullVelTrackSpeedCmPerSec, 1010.0, CameraMinVelTrackSpeedCmPerSec + 50.0, 4000.0);
		San(CameraFreeLookRecenterDelaySec, 2.2, 0.1, 10.0);
		San(CameraFreeLookRecenterTauSec, 0.45, 0.05, 5.0);
		San(CameraFreeLookPitchMinDeg, -65.0, -85.0, -5.0);
		San(CameraFreeLookPitchMaxDeg, 35.0, 5.0, 80.0);
		San(CameraBaseFovDeg, 90.0, 60.0, 120.0);
		San(CameraMaxFovBonusDeg, 28.5, 0.0, 35.0);
		San(CameraFovMaxSpeedCmPerSec, 3733.33333, 500.0, 12000.0);
		San(CameraAirTrickReacquireTauSec, 0.64, 0.02, 2.0);

		San(GrindCaptureRadiusCm, 260.0, 40.0, 320.0);
		San(GrindHeightOffsetCm, 42.0, 10.0, 150.0);
		San(RailroadGrindClearanceCm, 28.0, 0.0, 120.0);
		San(GrindStallSpeedCmPerSec, 10.0, 10.0, 1000.0);
		San(GrindMinEntrySpeedCmPerSec, 170.0, GrindStallSpeedCmPerSec + 40.0, 2000.0);
		San(GrindFrictionDecelCmPerSec2, 55.0, 0.0, 500.0);
		San(GrindFlatFrictionDecelCmPerSec2, 260.0, 40.0, 1200.0);
		San(GrindDownhillBoost, 1.2, 0.5, 3.0);
		San(GrindOllieUpVelCmPerSec, 580.0, 100.0, 1800.0);
		San(GrindOllieSideVelCmPerSec, 260.0, 0.0, 1200.0);
		San(GrindReleaseHopUpVelCmPerSec, 340.0, 50.0, 1000.0);
		San(GrindReenterCooldownSec, 0.45, 0.05, 2.0);
		San(GrindPositionStiffness, 52.0, 6.0, 90.0);
		San(GrindLeanMaxDeg, 18.0, 0.0, 40.0);
		San(GrindBalanceDifficulty, 1.0, 0.25, 2.5);
		San(WipeoutDurationSec, 1.6, 0.5, 8.0);
		San(ComboGraceSec, 2.25, 1.0, 12.0);
		San(SfxVolume, 0.75, 0.0, 1.0);
	}
};

struct FSledInputState
{
	double Throttle = 0.0;
	double Brake = 0.0;
	double Steer = 0.0;
	double YawInputQE = 0.0;
	bool bSpaceHeld = false;
	bool bSpaceJustPressed = false;
	bool bBarrelRollHeld = false;
	bool bGrindReadyHeld = false;
	bool bGrabHeld = false;
	bool bFlipTrickHeld = false;
	bool bLeanForwardHeld = false;
	bool bMenuPauseBrake = false;
	bool bCancelWipeoutJustPressed = false;
	uint8_t RequestedGrabTrickId = 0;
	uint8_t RequestedGrindTrickId = 0;
	uint8_t RequestedCartFlipId = 0;
	int8_t RequestedRevertDir = 0;
};

enum class EVertSurfaceKind : uint8_t
{
	None = 0,
	BuildableSurface,
	QuarterPipe,
	BlockedVert
};

struct FSledGroundProbe
{
	DVec3 LocalAnchor{};
	bool bHit = false;
	EVertSurfaceKind VertKind = EVertSurfaceKind::None;
	DVec3 HitPoint{};
	DVec3 HitNormal{0.0, 0.0, 1.0};
	double HitDistanceCm = 0.0;
};

struct FSledVertProbe
{
	bool bValid = false;
	FSledGroundProbe CenterHit{};
	FSledGroundProbe AheadHit{};
};

// Normal.Z window identifying curved/vertical QuarterPipe walls while rejecting flat top decks and underside overhangs.
inline constexpr double kVertSurfaceMaxNormalZ = 0.985;
inline constexpr double kVertSurfaceMinNormalZ = -0.10;

// Stored in upper bits of vanilla FFactoryCustomizationData::PatternRotation (exact multiples of 4 -> 0 deg mod 360, preserving custom colors & vanilla save compatibility).
inline constexpr uint8_t kVertTagNoVertBit = 0x10;
inline constexpr uint8_t kVertTagForceVertBit = 0x20;
inline constexpr uint8_t kGrindTagNoGrindBit = 0x40;
inline constexpr uint8_t kGrindTagForceGrindBit = 0x80;

struct FSledBodyState
{
	DVec3 Position{};
	DQuat Rotation{0.0, 0.0, 0.0, 1.0};
	DVec3 LinearVelocityCmPerSec{};
	DVec3 AngularVelocityRadPerSec{};
	double GravityZCmPerSec2 = -980.0;
	bool bHasDriver = false;
	bool bSubmergedInWater = false;
};

struct FSledGrindSample
{
	bool bValid = false;
	bool bStillOnSpline = false;
	bool bPositionIsSurfaceTop = false;
	EGrindSurfaceKind SurfaceKind = EGrindSurfaceKind::None;
	DVec3 SplinePosition{};
	DVec3 SplineTangent{1.0, 0.0, 0.0};
	DVec3 SplineUp{0.0, 0.0, 1.0};
	double SplineDistanceCm = 0.0;
	double SplineLengthCm = 0.0;
	double DistanceToSplineCm = 0.0;
};

struct FSledTrickState
{
	bool bInAirTrick = false;
	bool bGrinding = false;
	EGrindSurfaceKind GrindSurface = EGrindSurfaceKind::None;
	double AirTimeSeconds = 0.0;
	double AccumulatedPitchDeg = 0.0;
	double AccumulatedRollDeg = 0.0;
	double AccumulatedYawDeg = 0.0;
	int32_t Frontflips = 0;
	int32_t Backflips = 0;
	int32_t BarrelRolls = 0;
	int32_t SpinHalfTurns = 0;
	double CurrentGrindDistanceMeters = 0.0;
	double CurrentGrindDurationSeconds = 0.0;
	ELandingQuality LastLanding = ELandingQuality::None;
};

struct FSledTrickEvent
{
	ETrickEventType Type = ETrickEventType::AirborneStart;
	EGrindSurfaceKind GrindSurface = EGrindSurfaceKind::None;
	ELandingQuality LandingQuality = ELandingQuality::None;
	int32_t Frontflips = 0;
	int32_t Backflips = 0;
	int32_t BarrelRolls = 0;
	int32_t SpinHalfTurns = 0;
	uint8_t CartFlipId = 0;
	int32_t CartFlipRotations = 1;
	bool bCleanCatch = false;
	bool bSwitchStance = false;
	double AirTimeSeconds = 0.0;
	double GrindDistanceMeters = 0.0;
};

// Fixed POD spin profile so Chaos PT callback reads cart-flip definitions with zero allocations.
struct FCartFlipSpinSpec
{
	uint8_t Id = 0;
	DVec3 SpinRateDegPerSec{};
};

struct FSledSimState
{
	bool bGrounded = false;
	bool bEffectivelyAirborne = false;
	bool bIsGrinding = false;
	bool bSelfRightingActive = false;
	bool bBladeCarveActive = false;
	bool bIsWipedOut = false;
	bool bOnVertRamp = false;
	bool bInVertAir = false;
	bool bVertDescending = false;
	bool bHasVertLipZ = false;
	bool bRidingSwitch = false;
	bool bLeanPumpSuppressed = false;
	double LeanPumpBlend = 0.0;
	double LeanPumpSolidGroundSec = 0.0;
	double VertAirTimerSec = 0.0;
	double VertDropInGraceSec = 0.0;
	double VertRolloutGraceSec = 0.0;
	DVec3 VertLipAnchorPos{};
	double VertSpeedCmPerSec = 0.0;
	double VertSignedSpeedCmPerSec = 0.0;
	double VertSideSpeedCmPerSec = 0.0;
	double VertClimbPeakSteepnessZ = 1.0;
	double VertStableDescentRampSec = 0.0;
	double VertSpineTransferReadySec = 0.0;
	double VertApproachTimerSec = 0.0;
	double VertApproachMinZ = 1.0;
	DVec3 VertApproachInwardDir{1.0, 0.0, 0.0};
	DVec3 VertCurveNormal{0.0, 0.0, 1.0};
	double VertLipZ = 0.0;
	double GrindFlatDurationSec = 0.0;
	double ReverseHoldTimerSec = 0.0;
	bool bRevertActive = false;
	double RevertTimerSec = 0.0;
	double RevertDirection = 1.0;
	double RevertCooldownSec = 0.0;
	DVec3 RevertStartForward{1.0, 0.0, 0.0};
	uint8_t ActiveGrabTrickId = 0;
	uint8_t ActiveGrindTrickId = 0;
	uint8_t CommittedGrabTrickId = 0;
	uint8_t ActiveCartFlipId = 0;
	uint8_t LastCaughtCartFlipId = 0;
	uint8_t LastUncaughtCartFlipId = 0;
	double WipeoutTimerSec = 0.0;
	double EdgeAngle = 0.0;
	double BladeEdgeBlend = 0.0;
	double BladeSustainTimerSec = 0.0;
	double VisualBankAngleDeg = 0.0;
	double GroundedTimeSec = 0.0;
	double AirTimeSec = 0.0;
	double TimeSinceGroundedSec = 10.0;
	double OllieCooldownSec = 0.0;
	double GrindCooldownSec = 0.0;
	double GrindLockTimerSec = 0.0;
	double GrindSpeedCmPerSec = 0.0;
	double GrindLeanAngleDeg = 0.0;
	double GrindBalancePos = 0.0;
	double GrindBalanceVel = 0.0;
	double GrindBalanceTimeSec = 0.0;
	double GrabCommitTimerSec = 0.0;
	double GrabSwapCooldownSec = 0.0;
	double CartFlipCommitTimerSec = 0.0;
	double CartFlipSwapCooldownSec = 0.0;
	double CartFlipRotations = 0.0;
	double CartFlipCatchPopTimerSec = 0.0;
	bool bCartFlipUncaughtRisk = false;
	bool bCartFlipWasHeld = false;
	bool bLastCartFlipCleanCatch = false;
	DVec3 CartFlipAnglesDeg{};
	double SmoothedForwardSpeedCmPerSec = 0.0;
	double SmoothedSlipAngleDeg = 0.0;
	bool bHasExpectedNextMaxSpeed = false;
	double ExpectedNextMaxSpeedCmPerSec = 0.0;
	DVec3 SmoothedGroundNormal{0.0, 0.0, 1.0};
	DVec3 VertWallNormal{1.0, 0.0, 0.0};
	FSledTrickState Trick{};
};

struct FSledForceOutput
{
	DVec3 LinearAccelCmPerSec2{};
	DVec3 AngularAccelRadPerSec2{};
	DVec3 LinearVelocityImpulseCmPerSec{};
	bool bApplyGrindVelocityTarget = false;
	DVec3 GrindVelocityTargetCmPerSec{};
	bool bApplyVertVelocityTarget = false;
	DVec3 VertVelocityTargetCmPerSec{};
	bool bApplyVertAngularVelocityTarget = false;
	DVec3 VertAngularVelocityTargetRadPerSec{};
	double VisualBankAngleDeg = 0.0;
	bool bShouldWakeBody = false;
	std::vector<FSledTrickEvent> Events{};
};

struct FSledCameraInput
{
	DVec3 SledPosition{};
	DQuat SledRotation{0.0, 0.0, 0.0, 1.0};
	DVec3 SledVelocityCmPerSec{};
	bool bIsAirborne = false;
	bool bIsGrinding = false;
	bool bInVertMode = false;
	bool bSpaceHeld = false;
	bool bAirTrickCameraLock = false;
	bool bRidingSwitch = false;
	double LookDeltaYawDeg = 0.0;
	double LookDeltaPitchDeg = 0.0;
	bool bResetFreeLook = false;
};

struct FSledCameraState
{
	bool bInitialized = false;
	DVec3 SmoothedPivotPos{};
	double ChaseYawDeg = 0.0;
	double ChasePitchDeg = -14.0;
	double FreeLookOffsetYawDeg = 0.0;
	double FreeLookOffsetPitchDeg = 0.0;
	double TimeSinceLookInputSec = 10.0;
	double CurrentFovDeg = 90.0;
	bool bWasTrickLocked = false;
};

struct FSledCameraOutput
{
	DVec3 PivotWorldPosition{};
	double ArmYawDeg = 0.0;
	double ArmPitchDeg = -14.0;
	double ArmRollDeg = 0.0;
	double FovDeg = 90.0;
	double ArmLengthCm = 460.0;
};

} // namespace CupSled::Core
