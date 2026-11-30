#include "Core/SledPhysics.h"
#include "Core/SledMath.h"
#include "Core/SledTrickCatalog.h"

#include <algorithm>
#include <cmath>

namespace CupSled::Core
{

namespace
{

inline constexpr double kVertRolloutGraceSec = 0.30;
inline constexpr double kChassisOriginOffsetCm = 35.0;

double MoveToward(double Current, double Target, double MaxDelta)
{
	if (MaxDelta <= 0.0)
	{
		return Current;
	}
	const double Diff = Target - Current;
	if (std::fabs(Diff) <= MaxDelta)
	{
		return Target;
	}
	return Current + ((Diff > 0.0) ? MaxDelta : -MaxDelta);
}

// Analytical exponential damping gain so explicit integration never overshoots or rings at low FPS.
double SafeDampingGain(double Rate, double Dt)
{
	if (Rate <= 0.0 || Dt <= 1e-6)
	{
		return std::max(0.0, Rate);
	}
	return (1.0 - std::exp(-Rate * Dt)) / Dt;
}

void QuatToAxisAngle(const DQuat& Q, DVec3& OutAxis, double& OutAngleRad)
{
	const DQuat NQ = QuatNormalize(Q);
	const double W = ClampValue(NQ.W, -1.0, 1.0);
	const double SinHalf = std::sqrt(std::max(0.0, 1.0 - W * W));
	if (SinHalf <= 1e-6)
	{
		OutAxis = {0.0, 0.0, 1.0};
		OutAngleRad = 0.0;
		return;
	}
	OutAxis = {NQ.X / SinHalf, NQ.Y / SinHalf, NQ.Z / SinHalf};
	OutAngleRad = 2.0 * std::atan2(SinHalf, W);
	if (OutAngleRad > kPi)
	{
		OutAngleRad -= 2.0 * kPi;
		OutAxis = Scale(OutAxis, -1.0);
	}
}

DVec3 RotateVecAroundAxis(const DVec3& V, const DVec3& UnitAxis, double AngleRad)
{
	const double CosA = std::cos(AngleRad);
	const double SinA = std::sin(AngleRad);
	const DVec3 Term1 = Scale(V, CosA);
	const DVec3 Term2 = Scale(Cross(UnitAxis, V), SinA);
	const DVec3 Term3 = Scale(UnitAxis, Dot(UnitAxis, V) * (1.0 - CosA));
	return Add(Term1, Add(Term2, Term3));
}

int32_t CountFullRotations(double Degrees, double ForgivenessDeg)
{
	const double AbsDeg = std::fabs(Degrees);
	if (AbsDeg < (360.0 - ForgivenessDeg))
	{
		return 0;
	}
	return static_cast<int32_t>(std::floor((AbsDeg + ForgivenessDeg) / 360.0));
}

int32_t CountHalfTurns(double Degrees, double ForgivenessDeg)
{
	const double AbsDeg = std::fabs(Degrees);
	if (AbsDeg < (180.0 - ForgivenessDeg))
	{
		return 0;
	}
	return static_cast<int32_t>(std::floor((AbsDeg + ForgivenessDeg) / 180.0));
}

FSledTrickEvent MakeTrickEvent(ETrickEventType Type, const FSledTrickState& Trick, bool bSwitchStance = false)
{
	FSledTrickEvent Ev;
	Ev.Type = Type;
	Ev.GrindSurface = Trick.GrindSurface;
	Ev.LandingQuality = Trick.LastLanding;
	Ev.Frontflips = Trick.Frontflips;
	Ev.Backflips = Trick.Backflips;
	Ev.BarrelRolls = Trick.BarrelRolls;
	Ev.SpinHalfTurns = Trick.SpinHalfTurns;
	Ev.bSwitchStance = bSwitchStance;
	Ev.AirTimeSeconds = Trick.AirTimeSeconds;
	Ev.GrindDistanceMeters = Trick.CurrentGrindDistanceMeters;
	return Ev;
}

void ResetAirTrickCounters(FSledTrickState& Trick)
{
	Trick.bInAirTrick = false;
	Trick.AirTimeSeconds = 0.0;
	Trick.AccumulatedPitchDeg = 0.0;
	Trick.AccumulatedRollDeg = 0.0;
	Trick.AccumulatedYawDeg = 0.0;
	Trick.Frontflips = 0;
	Trick.Backflips = 0;
	Trick.BarrelRolls = 0;
	Trick.SpinHalfTurns = 0;
}

void ResetAirTrickExtras(FSledSimState& State)
{
	State.bInVertAir = false;
	State.bHasVertLipZ = false;
	State.VertAirTimerSec = 0.0;
	State.VertLipZ = 0.0;
	State.ActiveGrabTrickId = 0;
	State.CommittedGrabTrickId = 0;
	State.GrabCommitTimerSec = 0.0;
	State.GrabSwapCooldownSec = 0.0;
	State.ActiveCartFlipId = 0;
	State.LastCaughtCartFlipId = 0;
	State.LastUncaughtCartFlipId = 0;
	State.CartFlipCommitTimerSec = 0.0;
	State.CartFlipSwapCooldownSec = 0.0;
	State.CartFlipRotations = 0.0;
	State.CartFlipCatchPopTimerSec = 0.0;
	State.bCartFlipUncaughtRisk = false;
	State.bCartFlipWasHeld = false;
	State.bLastCartFlipCleanCatch = false;
	State.CartFlipAnglesDeg = {};
}

void ResetVertCurveTracking(FSledSimState& State)
{
	State.bOnVertRamp = false;
	State.bVertDescending = false;
	State.VertSpeedCmPerSec = 0.0;
	State.VertSignedSpeedCmPerSec = 0.0;
	State.VertSideSpeedCmPerSec = 0.0;
	State.VertClimbPeakSteepnessZ = 1.0;
	State.VertStableDescentRampSec = 0.0;
	State.VertCurveNormal = {0.0, 0.0, 1.0};
}

DVec3 ComputeAirAutoLevelAccel(const DVec3& BoardUp, const DVec3& DesiredUp, const DVec3& AngularVel,
                               const DVec3& WorldUp, double Stiffness, double Damping, double Dt, double YawDampRate)
{
	const DQuat QLevel = ShortestArcQuat(BoardUp, DesiredUp);
	DVec3 LevelAxis;
	double LevelAng;
	QuatToAxisAngle(QLevel, LevelAxis, LevelAng);
	const DVec3 TiltVel = ProjectOnPlane(AngularVel, WorldUp);
	const double YawRate = Dot(AngularVel, WorldUp);
	const double EffAutoDamp = SafeDampingGain(Damping, Dt);
	return Add(Sub(Scale(LevelAxis, LevelAng * Stiffness), Scale(TiltVel, EffAutoDamp)),
	           Scale(WorldUp, -YawRate * SafeDampingGain(YawDampRate, Dt)));
}

void ResetVertApproachMemory(FSledSimState& State)
{
	State.VertApproachTimerSec = 0.0;
	State.VertApproachMinZ = 1.0;
	State.VertApproachInwardDir = {1.0, 0.0, 0.0};
}

void ResetGrindBalance(FSledSimState& State)
{
	State.GrindBalancePos = 0.0;
	State.GrindBalanceVel = 0.0;
	State.GrindBalanceTimeSec = 0.0;
}

void ResetGroundedMotionExtras(FSledSimState& State)
{
	State.VertDropInGraceSec = 0.0;
	State.VertRolloutGraceSec = 0.0;
	State.ReverseHoldTimerSec = 0.0;
	State.bRevertActive = false;
	State.RevertTimerSec = 0.0;
}

DVec3 ComputeRolloutLevelAngVel(const DVec3& BoardUp, const DVec3& TargetFloorN, const DVec3& CurAngVel)
{
	const DQuat QLevel = ShortestArcQuat(BoardUp, TargetFloorN);
	DVec3 LevelAxis;
	double LevelAng;
	QuatToAxisAngle(QLevel, LevelAxis, LevelAng);
	const double LevelRate = ClampValue(LevelAng * 10.0, 0.0, 6.0);
	const double YawRate = ClampValue(Dot(CurAngVel, TargetFloorN), -4.5, 4.5);
	return Add(Scale(LevelAxis, LevelRate), Scale(TargetFloorN, YawRate));
}

void ResetLeanPumpState(FSledSimState& State)
{
	State.bLeanPumpSuppressed = false;
	State.LeanPumpBlend = 0.0;
	State.LeanPumpSolidGroundSec = 0.0;
}

void SuppressLeanPump(FSledSimState& State)
{
	State.bLeanPumpSuppressed = true;
	State.LeanPumpBlend = 0.0;
	State.LeanPumpSolidGroundSec = 0.0;
}

void ApplyParkedDamping(const FSledBodyState& Body, const FSledTuningConfig& Config, double Dt, bool bRawGrounded,
                        const DVec3& BoardUp, const DVec3& GroundN, const DVec3& SuspensionLinearAccel,
                        const DVec3& SuspensionAngularAccel, FSledSimState& InOutState, FSledForceOutput& Out)
{
	if (InOutState.bIsGrinding)
	{
		InOutState.bIsGrinding = false;
		InOutState.Trick.bGrinding = false;
		Out.Events.push_back(MakeTrickEvent(ETrickEventType::GrindEnd, InOutState.Trick, InOutState.bRidingSwitch));
	}
	InOutState.ActiveGrindTrickId = 0;
	InOutState.bRidingSwitch = false;
	InOutState.VertLipAnchorPos = {};
	InOutState.GrindFlatDurationSec = 0.0;
	InOutState.RevertCooldownSec = 0.0;
	InOutState.RevertStartForward = {1.0, 0.0, 0.0};
	ResetVertCurveTracking(InOutState);
	ResetVertApproachMemory(InOutState);
	InOutState.VertSpineTransferReadySec = 0.0;
	ResetAirTrickExtras(InOutState);
	ResetGroundedMotionExtras(InOutState);
	ResetLeanPumpState(InOutState);
	InOutState.bBladeCarveActive = false;
	InOutState.BladeSustainTimerSec = 0.0;
	InOutState.BladeEdgeBlend = DampScalar(InOutState.BladeEdgeBlend, 0.0, Dt, 0.18);
	InOutState.EdgeAngle = MoveToward(InOutState.EdgeAngle, 0.0, Config.EdgeFallRate * Dt);
	InOutState.VisualBankAngleDeg = InOutState.EdgeAngle * Config.VisualCarveBankMaxDeg;
	Out.VisualBankAngleDeg = InOutState.VisualBankAngleDeg;

	Out.LinearAccelCmPerSec2 = SuspensionLinearAccel;
	Out.AngularAccelRadPerSec2 = SuspensionAngularAccel;

	if (bRawGrounded)
	{
		const double EffPark = SafeDampingGain(Config.UnoccupiedParkDrag, Dt);
		const DVec3 TanVel = ProjectOnPlane(Body.LinearVelocityCmPerSec, GroundN);
		Out.LinearAccelCmPerSec2 = Add(Out.LinearAccelCmPerSec2, Scale(TanVel, -EffPark));
		const DVec3 AlignQAxis = Cross(BoardUp, GroundN);
		Out.AngularAccelRadPerSec2 = Add(Out.AngularAccelRadPerSec2,
		                                 Sub(Scale(AlignQAxis, 14.0), Scale(Body.AngularVelocityRadPerSec, EffPark)));
	}
}

double WrapDeg180(double Deg)
{
	double R = std::fmod(Deg + 180.0, 360.0);
	if (R < 0.0)
	{
		R += 360.0;
	}
	return R - 180.0;
}

double MaxActiveAxisAngleErrorDeg(const DVec3& AnglesDeg, const DVec3& SpinRateDegPerSec)
{
	double MaxErr = 0.0;
	if (std::fabs(SpinRateDegPerSec.X) > 10.0)
	{
		MaxErr = std::max(MaxErr, std::fabs(WrapDeg180(AnglesDeg.X)));
	}
	if (std::fabs(SpinRateDegPerSec.Y) > 10.0)
	{
		MaxErr = std::max(MaxErr, std::fabs(WrapDeg180(AnglesDeg.Y)));
	}
	if (std::fabs(SpinRateDegPerSec.Z) > 10.0)
	{
		MaxErr = std::max(MaxErr, std::fabs(WrapDeg180(AnglesDeg.Z)));
	}
	return MaxErr;
}

void AdvanceCartFlipSpin(FSledSimState& State, const FCartFlipSpinSpec& Spec, double Dt)
{
	double HangScale = 1.0;
	if (State.CartFlipRotations >= 0.50 &&
	    MaxActiveAxisAngleErrorDeg(State.CartFlipAnglesDeg, Spec.SpinRateDegPerSec) <= 55.0)
	{
		HangScale = 0.78;
	}
	const double EffectiveDt = Dt * HangScale;
	State.CartFlipAnglesDeg.X += Spec.SpinRateDegPerSec.X * EffectiveDt;
	State.CartFlipAnglesDeg.Y += Spec.SpinRateDegPerSec.Y * EffectiveDt;
	State.CartFlipAnglesDeg.Z += Spec.SpinRateDegPerSec.Z * EffectiveDt;
	const double MaxDeg = std::max({std::fabs(State.CartFlipAnglesDeg.X), std::fabs(State.CartFlipAnglesDeg.Y),
	                                std::fabs(State.CartFlipAnglesDeg.Z)});
	State.CartFlipRotations = MaxDeg / 360.0;
}

void EmitCartFlipCaught(FSledSimState& State, FSledForceOutput& Out, bool bCleanCatch, double PopDurationSec,
                        double SwapCooldownSec)
{
	const int32_t CompletedRots = std::max(1, static_cast<int32_t>(std::llround(State.CartFlipRotations)));
	FSledTrickEvent CaughtEv = MakeTrickEvent(ETrickEventType::CartFlipCaught, State.Trick, State.bRidingSwitch);
	CaughtEv.CartFlipId = State.ActiveCartFlipId;
	CaughtEv.CartFlipRotations = CompletedRots;
	CaughtEv.bCleanCatch = bCleanCatch;
	Out.Events.push_back(CaughtEv);
	State.LastCaughtCartFlipId = State.ActiveCartFlipId;
	State.bLastCartFlipCleanCatch = bCleanCatch;
	State.ActiveCartFlipId = 0;
	State.LastUncaughtCartFlipId = 0;
	State.CartFlipAnglesDeg = {};
	State.CartFlipRotations = 0.0;
	State.CartFlipSwapCooldownSec = std::max(0.0, SwapCooldownSec);
	State.bCartFlipUncaughtRisk = false;
	State.CartFlipCatchPopTimerSec = PopDurationSec;
}

FCartFlipSpinSpec ResolveCartFlipSpec(uint8_t Id, const FCartFlipSpinSpec* CartFlipSpecs, int32_t NumCartFlipSpecs)
{
	if (Id == 0)
	{
		return {};
	}
	if (CartFlipSpecs != nullptr && NumCartFlipSpecs > 0)
	{
		for (int32_t i = 0; i < NumCartFlipSpecs; ++i)
		{
			if (CartFlipSpecs[i].Id == Id)
			{
				return CartFlipSpecs[i];
			}
		}
	}
	if (const FCartFlipTrickDef* Def = FindCartFlipTrickById(Id))
	{
		FCartFlipSpinSpec Out;
		Out.Id = Def->Id;
		Out.SpinRateDegPerSec = Def->SpinRateDegPerSec;
		return Out;
	}
	return {};
}

bool IsSpinSpecActive(const FCartFlipSpinSpec& Spec)
{
	return std::fabs(Spec.SpinRateDegPerSec.X) > 10.0 || std::fabs(Spec.SpinRateDegPerSec.Y) > 10.0 ||
	       std::fabs(Spec.SpinRateDegPerSec.Z) > 10.0;
}

void RecordExpectedNextMaxSpeed(const FSledBodyState& Body, const FSledForceOutput& Out, double Dt,
                                FSledSimState& InOutState)
{
	if (!Body.bHasDriver || Body.bSubmergedInWater)
	{
		InOutState.bHasExpectedNextMaxSpeed = false;
		InOutState.ExpectedNextMaxSpeedCmPerSec = 0.0;
		return;
	}
	if (Out.bApplyGrindVelocityTarget)
	{
		InOutState.ExpectedNextMaxSpeedCmPerSec = std::min(Length(Out.GrindVelocityTargetCmPerSec) + 250.0, 15000.0);
		InOutState.bHasExpectedNextMaxSpeed = true;
		return;
	}
	if (Out.bApplyVertVelocityTarget)
	{
		InOutState.ExpectedNextMaxSpeedCmPerSec = std::min(Length(Out.VertVelocityTargetCmPerSec) + 180.0, 15000.0);
		InOutState.bHasExpectedNextMaxSpeed = true;
		return;
	}
	const DVec3 TotalAccel = Add(Out.LinearAccelCmPerSec2, DVec3{0.0, 0.0, Body.GravityZCmPerSec2});
	const DVec3 PredictedVel =
	    Add(Add(Body.LinearVelocityCmPerSec, Out.LinearVelocityImpulseCmPerSec), Scale(TotalAccel, Dt));
	const double BaseCap = std::max(Length(Body.LinearVelocityCmPerSec), Length(PredictedVel));
	const double Slack = (InOutState.bOnVertRamp || InOutState.bInVertAir) ? 110.0 : 240.0;
	InOutState.ExpectedNextMaxSpeedCmPerSec = std::min(BaseCap + Slack, 15000.0);
	InOutState.bHasExpectedNextMaxSpeed = true;
}

} // namespace

bool ClampExternalContactVelocitySpike(DVec3& InOutVelCmPerSec, const FSledSimState& State, bool bHasDriver,
                                       bool bSubmergedInWater)
{
	if (!bHasDriver || bSubmergedInWater || State.bIsGrinding || !State.bHasExpectedNextMaxSpeed ||
	    !std::isfinite(State.ExpectedNextMaxSpeedCmPerSec) || State.ExpectedNextMaxSpeedCmPerSec <= 1.0)
	{
		return false;
	}
	if (!State.bGrounded && !State.bOnVertRamp && !State.bInVertAir && State.TimeSinceGroundedSec >= 0.20)
	{
		return false;
	}
	if (!IsFiniteVec(InOutVelCmPerSec))
	{
		InOutVelCmPerSec = {};
		return true;
	}
	const double Speed = Length(InOutVelCmPerSec);
	if (Speed > State.ExpectedNextMaxSpeedCmPerSec)
	{
		InOutVelCmPerSec = Scale(InOutVelCmPerSec, State.ExpectedNextMaxSpeedCmPerSec / Speed);
		return true;
	}
	return false;
}

void DefaultProbeLocalAnchors(DVec3 OutAnchors[5])
{
	// Anchors sit ~35 cm above mesh floor origin so swept probes start cleanly inside chassis hull.
	OutAnchors[0] = {58.0, -40.0, 35.0};  // Front-Left
	OutAnchors[1] = {58.0, 40.0, 35.0};   // Front-Right
	OutAnchors[2] = {-58.0, -40.0, 35.0}; // Rear-Left
	OutAnchors[3] = {-58.0, 40.0, 35.0};  // Rear-Right
	OutAnchors[4] = {95.0, 0.0, 44.0};    // Nose Rocker
}

bool IsSledUpsideDownOnGround(const DVec3& BoardUp, const DVec3& GroundN, bool bOnVertRamp, bool bInVertAir)
{
	if (bOnVertRamp || bInVertAir)
	{
		return false;
	}
	return (GroundN.Z >= 0.65) && (Dot(BoardUp, GroundN) < 0.25);
}

bool IsValidTopGrindApproach(const DVec3& SledPos, const DVec3& SledVel, const DVec3& SurfaceTopPt,
                             const DVec3& RailTan, const DVec3& RailUp, double DistAlongCm, double RailLengthCm,
                             double CaptureRadiusCm)
{
	if (!IsFiniteVec(SledPos) || !IsFiniteVec(SledVel) || !IsFiniteVec(SurfaceTopPt) || !IsFiniteVec(RailTan) ||
	    !IsFiniteVec(RailUp) || !std::isfinite(DistAlongCm) || !std::isfinite(RailLengthCm) ||
	    !std::isfinite(CaptureRadiusCm) || RailLengthCm < 60.0 || CaptureRadiusCm <= 1.0)
	{
		return false;
	}

	const double EndMargin = std::min(38.0, RailLengthCm * 0.12);
	if (DistAlongCm < EndMargin || DistAlongCm > (RailLengthCm - EndMargin))
	{
		return false;
	}

	const DVec3 SafeUp = SafeNormalize(RailUp, {0.0, 0.0, 1.0});
	const DVec3 SafeTan = SafeNormalize(RailTan, {1.0, 0.0, 0.0});
	const DVec3 Delta = Sub(SledPos, SurfaceTopPt);
	const double SignedUp = Dot(Delta, SafeUp);
	const double MaxUp = std::max(60.0, CaptureRadiusCm * 0.85);
	if (SignedUp < -8.0 || SignedUp > MaxUp)
	{
		return false;
	}

	const DVec3 DeltaPerp = Sub(Delta, Scale(SafeTan, Dot(Delta, SafeTan)));
	const DVec3 LatVec = Sub(DeltaPerp, Scale(SafeUp, SignedUp));
	const double LatDist = Length(LatVec);
	const double MaxLat =
	    (SignedUp < 25.0) ? std::min(CaptureRadiusCm * 0.45, 105.0) : std::min(CaptureRadiusCm * 0.55, 130.0);
	if (LatDist > MaxLat)
	{
		return false;
	}

	if (Dot(SledVel, SafeUp) > 420.0)
	{
		return false;
	}
	return true;
}

namespace
{
bool IsValidVertSlopeCandidate(const FSledGroundProbe& Hit)
{
	return Hit.bHit && IsFiniteVec(Hit.HitPoint) && IsFiniteVec(Hit.HitNormal) &&
	       Hit.VertKind != EVertSurfaceKind::None && Hit.VertKind != EVertSurfaceKind::BlockedVert;
}

FSledForceOutput StepSledPhysicsImpl(const FSledBodyState& Body, const FSledInputState& Input,
                                     const FSledGroundProbe Probes[5], const FSledGrindSample& GrindSample,
                                     const FSledTuningConfig& Config, double Dt, FSledSimState& InOutState,
                                     const FCartFlipSpinSpec* CartFlipSpecs, int32_t NumCartFlipSpecs,
                                     const FSledVertProbe* VertProbe)
{
	FSledForceOutput Out;

	InOutState.OllieCooldownSec = std::max(0.0, InOutState.OllieCooldownSec - Dt);
	InOutState.GrindCooldownSec = std::max(0.0, InOutState.GrindCooldownSec - Dt);
	InOutState.CartFlipCatchPopTimerSec = std::max(0.0, InOutState.CartFlipCatchPopTimerSec - Dt);
	InOutState.GrabSwapCooldownSec = std::max(0.0, InOutState.GrabSwapCooldownSec - Dt);
	InOutState.CartFlipSwapCooldownSec = std::max(0.0, InOutState.CartFlipSwapCooldownSec - Dt);
	InOutState.VertDropInGraceSec = std::max(0.0, InOutState.VertDropInGraceSec - Dt);
	InOutState.VertRolloutGraceSec = std::max(0.0, InOutState.VertRolloutGraceSec - Dt);
	InOutState.RevertCooldownSec = std::max(0.0, InOutState.RevertCooldownSec - Dt);
	InOutState.VertSpineTransferReadySec = std::max(0.0, InOutState.VertSpineTransferReadySec - Dt);
	InOutState.VertApproachTimerSec = std::max(0.0, InOutState.VertApproachTimerSec - Dt);
	if (InOutState.VertApproachTimerSec <= 0.0)
	{
		InOutState.VertApproachMinZ = 1.0;
	}

	DVec3 BoardFwd, BoardRight, BoardUp;
	QuatToBasis(Body.Rotation, BoardFwd, BoardRight, BoardUp);
	const DVec3 WorldUp{0.0, 0.0, 1.0};

	// Resolve center & lookahead vert probes (dedicated VertProbe when provided by Chaos GT sweep, or fallback from Probes[5] in standalone tests).
	FSledGroundProbe EffCenterHit{};
	FSledGroundProbe EffAheadHit{};
	const bool bHasDedicatedVertProbe = (VertProbe != nullptr && VertProbe->bValid);
	if (bHasDedicatedVertProbe)
	{
		EffCenterHit = VertProbe->CenterHit;
		EffAheadHit = VertProbe->AheadHit;
		if (!EffCenterHit.bHit || !IsFiniteVec(EffCenterHit.HitPoint) || !IsFiniteVec(EffCenterHit.HitNormal))
		{
			EffCenterHit.bHit = false;
		}
		else
		{
			EffCenterHit.HitNormal = SafeNormalize(EffCenterHit.HitNormal, WorldUp);
		}
		if (!EffAheadHit.bHit || !IsFiniteVec(EffAheadHit.HitPoint) || !IsFiniteVec(EffAheadHit.HitNormal))
		{
			EffAheadHit.bHit = false;
		}
		else
		{
			EffAheadHit.HitNormal = SafeNormalize(EffAheadHit.HitNormal, WorldUp);
		}
	}
	else
	{
		double BestCenterDistSq = 1e30;
		for (int32_t i = 0; i < 4; ++i)
		{
			if (Probes[i].bHit && IsFiniteVec(Probes[i].HitPoint) && IsFiniteVec(Probes[i].HitNormal))
			{
				const double DistSq = LengthSq(Sub(Probes[i].HitPoint, Body.Position));
				if (!EffCenterHit.bHit || DistSq < BestCenterDistSq)
				{
					BestCenterDistSq = DistSq;
					EffCenterHit = Probes[i];
					EffCenterHit.HitNormal = SafeNormalize(EffCenterHit.HitNormal, WorldUp);
				}
			}
		}
		if (!EffCenterHit.bHit && Probes[4].bHit && IsFiniteVec(Probes[4].HitPoint) && IsFiniteVec(Probes[4].HitNormal))
		{
			EffCenterHit = Probes[4];
			EffCenterHit.HitNormal = SafeNormalize(EffCenterHit.HitNormal, WorldUp);
		}
		if (Probes[4].bHit && IsFiniteVec(Probes[4].HitPoint) && IsFiniteVec(Probes[4].HitNormal))
		{
			EffAheadHit = Probes[4];
			EffAheadHit.HitNormal = SafeNormalize(EffAheadHit.HitNormal, WorldUp);
		}
		else
		{
			EffAheadHit = EffCenterHit;
		}
	}

	// Evaluate all 5 suspension probes against live substep body state.
	DVec3 SumGroundNormal{};
	int32_t DriveableHits = 0;
	bool bAnyQuarterPipeHit = false;
	bool bAnyBlockedVertHit = false;
	bool bAnyBuildableSlopeHit = false;
	DVec3 SteepestVertSurfaceN{0.0, 0.0, 1.0};
	DVec3 SteepestVertHitPoint{};
	double SteepestVertZ = 2.0;
	DVec3 SuspensionLinearAccel{};
	DVec3 SuspensionAngularAccel{};

	const double CurSpeed = Length(Body.LinearVelocityCmPerSec);
	const bool bVertGateEnabled = Config.bEnableVertRampSnap && (Config.VertRampSnapStrength > 0.01);
	const bool bAscendingVertAir = InOutState.bInVertAir && (Body.LinearVelocityCmPerSec.Z > 0.0);
	const bool bVertAirReadyForReentry = InOutState.bInVertAir && !bAscendingVertAir;
	const DVec3 RefGroundN =
	    (InOutState.bGrounded || InOutState.bOnVertRamp) ? InOutState.SmoothedGroundNormal : WorldUp;
	const double GroundStickExtendCm =
	    (!Input.bSpaceJustPressed && !InOutState.bLeanPumpSuppressed)
	        ? (InOutState.bOnVertRamp
	               ? 38.0
	               : (bVertAirReadyForReentry
	                      ? 32.0
	                      : (InOutState.bGrounded
	                             ? (18.0 * ClampValue(Config.GroundStickiness, 0.0, 1.0) +
	                                18.0 * ClampValue(InOutState.LeanPumpBlend, 0.0, 1.0) * Config.LeanPumpStrength)
	                             : 0.0)))
	        : 0.0;

	const bool bHaveConcaveApproach = (InOutState.VertApproachTimerSec > 0.0) && (InOutState.VertApproachMinZ <= 0.94);

	const DVec3 ReentryHorizOff{Body.Position.X - InOutState.VertLipAnchorPos.X,
	                            Body.Position.Y - InOutState.VertLipAnchorPos.Y, 0.0};
	const DVec3 ReentryInward = SafeNormalize(InOutState.VertWallNormal, {1.0, 0.0, 0.0});
	const bool bOnBowlSideOfLip = Dot(ReentryHorizOff, ReentryInward) > -50.0;
	const bool bHasVertWallAhead = (IsValidVertSlopeCandidate(EffCenterHit) && EffCenterHit.HitNormal.Z < 0.85) ||
	                               (IsValidVertSlopeCandidate(EffAheadHit) && EffAheadHit.HitNormal.Z < 0.85);
	const bool bCheckVertClimbCoping =
	    InOutState.bOnVertRamp && !InOutState.bVertDescending && (Body.LinearVelocityCmPerSec.Z > 120.0);
	const bool bCheckVertAirTopDeck = bVertAirReadyForReentry && InOutState.bHasVertLipZ &&
	                                  (Body.Position.Z > (InOutState.VertLipZ - 45.0)) &&
	                                  (bOnBowlSideOfLip || bHasVertWallAhead);

	for (int32_t Idx = 0; Idx < 5; ++Idx)
	{
		const FSledGroundProbe& P = Probes[Idx];
		if (!P.bHit || !IsFiniteVec(P.HitPoint) || !IsFiniteVec(P.HitNormal))
		{
			continue;
		}
		const DVec3 HitNormal = SafeNormalize(P.HitNormal, WorldUp);
		const bool bIgnoreVertClimbCopingHit =
		    bCheckVertClimbCoping && (Dot(HitNormal, WorldUp) > 0.72) && (Dot(HitNormal, RefGroundN) < 0.65);
		const bool bIgnoreVertAirTopDeckHit = bCheckVertAirTopDeck && (Dot(HitNormal, WorldUp) > 0.86);
		if (bIgnoreVertClimbCopingHit || bIgnoreVertAirTopDeckHit)
		{
			continue;
		}
		if (P.VertKind == EVertSurfaceKind::BlockedVert)
		{
			bAnyBlockedVertHit = true;
		}
		const DVec3 LocalAnchor = IsFiniteVec(P.LocalAnchor) ? P.LocalAnchor : DVec3{0.0, 0.0, 35.0};
		const DVec3 WorldOffset = QuatRotateVec(Body.Rotation, LocalAnchor);
		const DVec3 CornerWorld = Add(Body.Position, WorldOffset);
		const DVec3 VelAtCorner = Add(Body.LinearVelocityCmPerSec, Cross(Body.AngularVelocityRadPerSec, WorldOffset));

		const double HeightAboveHit = Dot(Sub(CornerWorld, P.HitPoint), HitNormal);
		const double Compression = std::min(Config.RestHeightCm, Config.RestHeightCm - HeightAboveHit);

		if (Compression > 1e-6 && HeightAboveHit > -Config.ProbeLengthCm)
		{
			const bool bRolloutSoftSpring = (InOutState.VertRolloutGraceSec > 0.0) && !Input.bSpaceJustPressed;
			const double NormComp = ClampValue(Compression / Config.RestHeightCm, 0.0, 1.0);
			double BumpScale = 1.0;
			if (!bRolloutSoftSpring && NormComp > Config.BumpStopThreshold)
			{
				const double Excess =
				    (NormComp - Config.BumpStopThreshold) / std::max(0.05, 1.0 - Config.BumpStopThreshold);
				BumpScale = 1.0 + Excess * (Config.BumpStopMultiplier - 1.0);
			}
			const double VelNormal = Dot(VelAtCorner, HitNormal);
			const double EffSpringDamp = SafeDampingGain(Config.SpringDamping * 4.0, Dt) * 0.25;
			double SpringAccel = Config.SpringStiffness * Compression * BumpScale - EffSpringDamp * VelNormal;
			SpringAccel = std::max(0.0, SpringAccel);

			if (InOutState.VertDropInGraceSec > 0.0 && Dot(HitNormal, WorldUp) < 0.80)
			{
				SpringAccel = 0.0;
			}
			else if (InOutState.bOnVertRamp)
			{
				const double VelBlend = ClampValue((VelNormal + 100.0) / 200.0, 0.0, 1.0);
				SpringAccel *= (0.65 + 0.25 * VelBlend);
			}

			if (Idx == 4)
			{
				// Nose-rocker probe lifts leading edge over lips/curbs and pitches nose gently up.
				SpringAccel *= bRolloutSoftSpring ? 1.0 : Config.NoseRockerBoost;
				SuspensionLinearAccel = Add(SuspensionLinearAccel, Scale(HitNormal, SpringAccel * 0.55));
				SuspensionAngularAccel = Add(SuspensionAngularAccel, Scale(BoardRight, -SpringAccel * 0.0018));
			}
			else
			{
				SuspensionLinearAccel = Add(SuspensionLinearAccel, Scale(HitNormal, SpringAccel));
				// Subtle differential torque lets terrain steps roll/pitch gently without destabilizing.
				SuspensionAngularAccel =
				    Add(SuspensionAngularAccel, Scale(Cross(WorldOffset, Scale(HitNormal, SpringAccel)), 0.00012));
			}
		}

		// Accept QuarterPipe buildables and continuous concave buildable curves while strictly rejecting flat 90-deg walls
		// and preventing upward-climbing vert launches from prematurely re-catching the lip wall.
		const bool bValidVertNormalWindow =
		    (Dot(HitNormal, WorldUp) >= kVertSurfaceMinNormalZ) && (Dot(HitNormal, WorldUp) < kVertSurfaceMaxNormalZ);
		const DVec3 ProbeHorizN{HitNormal.X, HitNormal.Y, 0.0};
		const bool bAlignedConcaveApproach = bHaveConcaveApproach && (LengthSq(ProbeHorizN) > 0.01) &&
		                                     (Dot(SafeNormalize(ProbeHorizN), InOutState.VertApproachInwardDir) > 0.55);
		const bool bAllowQuarterPipeProbe = (P.VertKind == EVertSurfaceKind::QuarterPipe) && !bAscendingVertAir;
		const bool bSmoothVertCurvedHit =
		    bVertGateEnabled && bValidVertNormalWindow && (P.VertKind != EVertSurfaceKind::BlockedVert) &&
		    (P.VertKind != EVertSurfaceKind::None) &&
		    (bAllowQuarterPipeProbe || (InOutState.bOnVertRamp && (Dot(HitNormal, RefGroundN) >= 0.35)) ||
		     (bVertAirReadyForReentry && (Dot(HitNormal, InOutState.VertWallNormal) >= 0.20)) ||
		     ((P.VertKind == EVertSurfaceKind::BuildableSurface) && !bAscendingVertAir && (CurSpeed > 220.0) &&
		      (bAlignedConcaveApproach || (InOutState.bGrounded && (Dot(HitNormal, RefGroundN) >= 0.55)))));
		const bool bDriveableSlope = (Dot(HitNormal, WorldUp) >= Config.MaxDriveableSlopeCos) || bSmoothVertCurvedHit;

		if (HeightAboveHit <= (Config.RestHeightCm + 10.0 + GroundStickExtendCm) &&
		    HeightAboveHit > -Config.ProbeLengthCm && bDriveableSlope)
		{
			SumGroundNormal = Add(SumGroundNormal, HitNormal);
			++DriveableHits;
			if (bValidVertNormalWindow && !bAscendingVertAir && (bAllowQuarterPipeProbe || bSmoothVertCurvedHit))
			{
				if (P.VertKind == EVertSurfaceKind::QuarterPipe)
				{
					bAnyQuarterPipeHit = true;
				}
				else if (P.VertKind == EVertSurfaceKind::BuildableSurface)
				{
					bAnyBuildableSlopeHit = true;
				}
				if (HitNormal.Z < SteepestVertZ)
				{
					SteepestVertZ = HitNormal.Z;
					SteepestVertSurfaceN = HitNormal;
					SteepestVertHitPoint = P.HitPoint;
				}
			}
		}
	}

	// Incorporate dedicated lookahead/center VertProbe hits for QuarterPipe/Buildable slope awareness (never override BlockedVert).
	auto AccumulateVertProbeCandidate = [&](const FSledGroundProbe& VP)
	{
		if (bAscendingVertAir || bAnyBlockedVertHit)
		{
			return;
		}
		if (VP.bHit && VP.VertKind == EVertSurfaceKind::BlockedVert)
		{
			bAnyBlockedVertHit = true;
			return;
		}
		if (!IsValidVertSlopeCandidate(VP))
		{
			return;
		}
		const DVec3 VN = SafeNormalize(VP.HitNormal, WorldUp);
		if (VN.Z < kVertSurfaceMinNormalZ || VN.Z >= kVertSurfaceMaxNormalZ)
		{
			return;
		}
		if (VP.VertKind == EVertSurfaceKind::QuarterPipe)
		{
			bAnyQuarterPipeHit = true;
		}
		else if (VP.VertKind == EVertSurfaceKind::BuildableSurface)
		{
			bAnyBuildableSlopeHit = true;
		}
		if (VN.Z < SteepestVertZ)
		{
			SteepestVertZ = VN.Z;
			SteepestVertSurfaceN = VN;
			SteepestVertHitPoint = VP.HitPoint;
		}
	};
	if (bVertGateEnabled && !bAscendingVertAir)
	{
		AccumulateVertProbeCandidate(EffCenterHit);
		if (InOutState.bOnVertRamp || InOutState.bInVertAir)
		{
			AccumulateVertProbeCandidate(EffAheadHit);
		}
	}

	constexpr double kMaxSuspensionAccelCmPerSec2 = 6500.0;
	const double SuspMagSq = LengthSq(SuspensionLinearAccel);
	if (SuspMagSq > kMaxSuspensionAccelCmPerSec2 * kMaxSuspensionAccelCmPerSec2)
	{
		const double SuspClampScale = kMaxSuspensionAccelCmPerSec2 / std::sqrt(SuspMagSq);
		SuspensionLinearAccel = Scale(SuspensionLinearAccel, SuspClampScale);
		SuspensionAngularAccel = Scale(SuspensionAngularAccel, SuspClampScale);
	}

	const DVec3 RawGroundNormal = (DriveableHits > 0) ? SafeNormalize(SumGroundNormal, WorldUp) : WorldUp;
	if (InOutState.VertRolloutGraceSec > 0.0 && !InOutState.bOnVertRamp && !Input.bSpaceJustPressed &&
	    DriveableHits > 0 && Dot(RawGroundNormal, WorldUp) >= 0.85)
	{
		const double VelAlongRawN = Dot(Body.LinearVelocityCmPerSec, RawGroundNormal);
		if (VelAlongRawN >= -25.0)
		{
			const double MaxNormSusp = std::max(0.0, -Body.GravityZCmPerSec2) * 1.15;
			const double NormSusp = Dot(SuspensionLinearAccel, RawGroundNormal);
			if (NormSusp > MaxNormSusp)
			{
				SuspensionLinearAccel = Sub(SuspensionLinearAccel, Scale(RawGroundNormal, NormSusp - MaxNormSusp));
			}
		}
		SuspensionAngularAccel = Scale(SuspensionAngularAccel, 0.35);
	}
	const bool bInOllieLiftoff = (InOutState.OllieCooldownSec > std::max(0.0, Config.OllieCooldownSec - 0.14)) &&
	                             (Dot(Body.LinearVelocityCmPerSec, RawGroundNormal) > 80.0);
	if (bInOllieLiftoff)
	{
		SuspensionLinearAccel = {};
		SuspensionAngularAccel = {};
	}
	const bool bPrevRawGrounded = InOutState.bGrounded;
	const bool bRawGrounded = (DriveableHits > 0) && !bInOllieLiftoff;
	const bool bWasOnVert = InOutState.bOnVertRamp;
	const DVec3 VertSmoothTarget =
	    (InOutState.bOnVertRamp && SteepestVertZ < 2.0) ? SteepestVertSurfaceN : RawGroundNormal;
	const bool bQuickVertTau =
	    InOutState.bOnVertRamp || (bVertGateEnabled && !bAnyBlockedVertHit && bRawGrounded && bAnyQuarterPipeHit &&
	                               (SteepestVertZ < 0.90) && (CurSpeed > 180.0));
	if (bRawGrounded)
	{
		if (!bPrevRawGrounded && InOutState.bEffectivelyAirborne)
		{
			InOutState.SmoothedGroundNormal = VertSmoothTarget;
		}
		else
		{
			InOutState.SmoothedGroundNormal = SafeNormalize(
			    DampVec3(InOutState.SmoothedGroundNormal, VertSmoothTarget, Dt, bQuickVertTau ? 0.012 : 0.035),
			    WorldUp);
		}
		InOutState.GroundedTimeSec += Dt;
		InOutState.TimeSinceGroundedSec = 0.0;
	}
	else
	{
		InOutState.GroundedTimeSec = 0.0;
		InOutState.TimeSinceGroundedSec += Dt;
	}
	InOutState.bGrounded = bRawGrounded;

	// Unoccupied or submerged sled: keep parked and exit early.
	if (!Body.bHasDriver || Body.bSubmergedInWater)
	{
		InOutState.bIsWipedOut = false;
		InOutState.WipeoutTimerSec = 0.0;
		ResetGrindBalance(InOutState);
		ApplyParkedDamping(Body, Config, Dt, bRawGrounded, BoardUp, InOutState.SmoothedGroundNormal,
		                   SuspensionLinearAccel, SuspensionAngularAccel, InOutState, Out);
		if (!bRawGrounded && Body.bSubmergedInWater)
		{
			const double EffWater = SafeDampingGain(3.5, Dt);
			Out.LinearAccelCmPerSec2 = Add(Out.LinearAccelCmPerSec2, Scale(Body.LinearVelocityCmPerSec, -EffWater));
			Out.AngularAccelRadPerSec2 =
			    Add(Out.AngularAccelRadPerSec2, Scale(Body.AngularVelocityRadPerSec, -EffWater));
		}
		return Out;
	}

	if (Input.bCancelWipeoutJustPressed && InOutState.bIsWipedOut)
	{
		InOutState.bIsWipedOut = false;
		InOutState.WipeoutTimerSec = 0.0;
	}

	if (Input.bMenuPauseBrake)
	{
		ApplyParkedDamping(Body, Config, Dt, bRawGrounded, BoardUp, InOutState.SmoothedGroundNormal,
		                   SuspensionLinearAccel, SuspensionAngularAccel, InOutState, Out);
		return Out;
	}

	Out.bShouldWakeBody = true;
	const bool bPrevAirborne = InOutState.bEffectivelyAirborne;

	// Reliable Grind Magnetism & Snap-In (Hold Ctrl to grind; release Ctrl for light hop)
	if (!Config.bEnableGrindTestMode && InOutState.bIsGrinding)
	{
		InOutState.bIsGrinding = false;
		InOutState.ActiveGrindTrickId = 0;
		InOutState.Trick.bGrinding = false;
		ResetGrindBalance(InOutState);
		Out.Events.push_back(MakeTrickEvent(ETrickEventType::GrindEnd, InOutState.Trick, InOutState.bRidingSwitch));
	}

	if (Config.bEnableGrindTestMode && Input.bGrindReadyHeld && !InOutState.bIsGrinding && !InOutState.bIsWipedOut &&
	    InOutState.GrindCooldownSec <= 0.0 && GrindSample.bValid)
	{
		const double TotalBodySpeed = Length(Body.LinearVelocityCmPerSec);
		if (GrindSample.DistanceToSplineCm <= Config.GrindCaptureRadiusCm && Body.LinearVelocityCmPerSec.Z < 480.0 &&
		    TotalBodySpeed >= Config.GrindMinEntrySpeedCmPerSec)
		{
			const DVec3 Tan = SafeNormalize(GrindSample.SplineTangent, BoardFwd);
			const double SpeedAlong = Dot(Body.LinearVelocityCmPerSec, Tan);
			const double EntrySpeed = std::max(SpeedAlong, TotalBodySpeed * 0.85);
			InOutState.bIsGrinding = true;
			ResetVertCurveTracking(InOutState);
			ResetVertApproachMemory(InOutState);
			InOutState.VertSpineTransferReadySec = 0.0;
			InOutState.bEffectivelyAirborne = false;
			InOutState.GrindFlatDurationSec = 0.0;
			InOutState.GrindBalancePos = 0.0;
			InOutState.GrindBalanceTimeSec = 0.0;
			InOutState.GrindBalanceVel =
			    Config.bEnableGrindBalanceMeter ? ((std::fabs(Input.Steer) > 0.1) ? (Input.Steer * 0.35) : 0.22) : 0.0;
			ResetAirTrickExtras(InOutState);
			ResetGroundedMotionExtras(InOutState);
			ResetLeanPumpState(InOutState);
			InOutState.ActiveGrindTrickId = (Input.RequestedGrindTrickId != 0) ? Input.RequestedGrindTrickId : 21;
			InOutState.bBladeCarveActive = false;
			InOutState.BladeSustainTimerSec = 0.0;
			InOutState.BladeEdgeBlend = 0.0;
			InOutState.AirTimeSec = 0.0;
			InOutState.GrindLockTimerSec = 0.14;
			InOutState.GrindSpeedCmPerSec =
			    ClampValue(EntrySpeed, Config.GrindMinEntrySpeedCmPerSec, Config.MaxSpeedCmPerSec);
			InOutState.GrindLeanAngleDeg = 0.0;
			ResetAirTrickCounters(InOutState.Trick);
			InOutState.Trick.bGrinding = true;
			InOutState.Trick.GrindSurface = GrindSample.SurfaceKind;
			InOutState.Trick.CurrentGrindDistanceMeters = 0.0;
			InOutState.Trick.CurrentGrindDurationSeconds = 0.0;
			Out.Events.push_back(
			    MakeTrickEvent(ETrickEventType::GrindStart, InOutState.Trick, InOutState.bRidingSwitch));
		}
	}

	if (InOutState.bIsGrinding)
	{
		InOutState.GrindLockTimerSec = std::max(0.0, InOutState.GrindLockTimerSec - Dt);
		if (!GrindSample.bValid || !GrindSample.bStillOnSpline)
		{
			InOutState.bIsGrinding = false;
			InOutState.ActiveGrindTrickId = 0;
			InOutState.Trick.bGrinding = false;
			InOutState.GrindFlatDurationSec = 0.0;
			InOutState.GrindCooldownSec = 0.25;
			ResetGrindBalance(InOutState);
			Out.Events.push_back(MakeTrickEvent(ETrickEventType::GrindEnd, InOutState.Trick, InOutState.bRidingSwitch));
		}
		else if (Input.bSpaceJustPressed)
		{
			const DVec3 RailTan = SafeNormalize(GrindSample.SplineTangent, BoardFwd);
			const DVec3 RailUp = SafeNormalize(GrindSample.SplineUp, WorldUp);
			const DVec3 RailRight = SafeNormalize(Cross(RailUp, RailTan), BoardRight);

			Out.LinearVelocityImpulseCmPerSec = Add(Scale(RailUp, Config.GrindOllieUpVelCmPerSec),
			                                        Scale(RailRight, Input.Steer * Config.GrindOllieSideVelCmPerSec));

			InOutState.bIsGrinding = false;
			InOutState.ActiveGrindTrickId = 0;
			InOutState.Trick.bGrinding = false;
			InOutState.GrindFlatDurationSec = 0.0;
			InOutState.GrindCooldownSec = Config.GrindReenterCooldownSec;
			InOutState.OllieCooldownSec = Config.OllieCooldownSec;
			InOutState.TimeSinceGroundedSec = Config.AirDebounceSec + 0.05;
			InOutState.bGrounded = false;
			InOutState.bEffectivelyAirborne = true;
			ResetGrindBalance(InOutState);
			SuppressLeanPump(InOutState);
			ResetAirTrickCounters(InOutState.Trick);
			InOutState.Trick.bInAirTrick = true;

			Out.Events.push_back(MakeTrickEvent(ETrickEventType::GrindEnd, InOutState.Trick, InOutState.bRidingSwitch));
			Out.Events.push_back(
			    MakeTrickEvent(ETrickEventType::AirborneStart, InOutState.Trick, InOutState.bRidingSwitch));
			Out.VisualBankAngleDeg = 0.0;
			return Out;
		}
		else if (!Input.bGrindReadyHeld)
		{
			// Releasing Ctrl exits the grind with a clean light hop.
			const DVec3 RailTan = SafeNormalize(GrindSample.SplineTangent, BoardFwd);
			const DVec3 RailUp = SafeNormalize(GrindSample.SplineUp, WorldUp);
			const DVec3 RailRight = SafeNormalize(Cross(RailUp, RailTan), BoardRight);

			Out.LinearVelocityImpulseCmPerSec =
			    Add(Scale(RailUp, Config.GrindReleaseHopUpVelCmPerSec), Scale(RailRight, Input.Steer * 160.0));

			InOutState.bIsGrinding = false;
			InOutState.ActiveGrindTrickId = 0;
			InOutState.Trick.bGrinding = false;
			InOutState.GrindFlatDurationSec = 0.0;
			InOutState.GrindCooldownSec = 0.35;
			InOutState.OllieCooldownSec = Config.OllieCooldownSec * 0.5;
			InOutState.TimeSinceGroundedSec = Config.AirDebounceSec + 0.05;
			InOutState.bGrounded = false;
			InOutState.bEffectivelyAirborne = true;
			ResetGrindBalance(InOutState);
			ResetLeanPumpState(InOutState);
			ResetAirTrickCounters(InOutState.Trick);
			InOutState.Trick.bInAirTrick = true;

			Out.Events.push_back(MakeTrickEvent(ETrickEventType::GrindEnd, InOutState.Trick, InOutState.bRidingSwitch));
			Out.Events.push_back(
			    MakeTrickEvent(ETrickEventType::AirborneStart, InOutState.Trick, InOutState.bRidingSwitch));
			Out.VisualBankAngleDeg = 0.0;
			return Out;
		}
		else
		{
			InOutState.ActiveGrindTrickId = (Input.RequestedGrindTrickId != 0) ? Input.RequestedGrindTrickId : 21;
			InOutState.ActiveGrabTrickId = 0;
			const DVec3 RailTan = SafeNormalize(GrindSample.SplineTangent, BoardFwd);
			const DVec3 RailUp = SafeNormalize(GrindSample.SplineUp, WorldUp);
			const DVec3 RailRight = SafeNormalize(Cross(RailUp, RailTan), BoardRight);

			bool bBalanceBailed = false;
			if (Config.bEnableGrindBalanceMeter)
			{
				InOutState.GrindBalanceTimeSec += Dt;
				const double Diff = ClampValue(Config.GrindBalanceDifficulty, 0.25, 2.5);
				const double Instability = (1.65 + 0.32 * InOutState.GrindBalanceTimeSec) * Diff;
				const double Wave = 0.38 * Diff * std::sin(InOutState.GrindBalanceTimeSec * 3.7);
				const double BalAccel = InOutState.GrindBalancePos * Instability + Wave + Input.Steer * 4.4 -
				                        InOutState.GrindBalanceVel * 1.9;
				InOutState.GrindBalanceVel = ClampValue(InOutState.GrindBalanceVel + BalAccel * Dt, -3.5, 3.5);
				InOutState.GrindBalancePos += InOutState.GrindBalanceVel * Dt;
				if (std::fabs(InOutState.GrindBalancePos) >= 1.0 && InOutState.GrindLockTimerSec <= 0.0)
				{
					bBalanceBailed = true;
				}
			}
			else
			{
				ResetGrindBalance(InOutState);
			}

			if (bBalanceBailed)
			{
				const double TipSign = (InOutState.GrindBalancePos >= 0.0) ? 1.0 : -1.0;
				Out.LinearVelocityImpulseCmPerSec = Add(Scale(RailUp, 140.0), Scale(RailRight, TipSign * 240.0));

				InOutState.bIsGrinding = false;
				InOutState.ActiveGrindTrickId = 0;
				InOutState.Trick.bGrinding = false;
				InOutState.GrindFlatDurationSec = 0.0;
				InOutState.GrindCooldownSec = 0.85;
				InOutState.bIsWipedOut = true;
				InOutState.WipeoutTimerSec = Config.WipeoutDurationSec;
				InOutState.TimeSinceGroundedSec = Config.AirDebounceSec + 0.05;
				InOutState.bGrounded = false;
				InOutState.bEffectivelyAirborne = true;
				ResetGrindBalance(InOutState);
				ResetAirTrickCounters(InOutState.Trick);
				InOutState.Trick.LastLanding = ELandingQuality::Bail;

				Out.Events.push_back(
				    MakeTrickEvent(ETrickEventType::GrindEnd, InOutState.Trick, InOutState.bRidingSwitch));
				Out.Events.push_back(
				    MakeTrickEvent(ETrickEventType::Bailed, InOutState.Trick, InOutState.bRidingSwitch));
				Out.VisualBankAngleDeg = 0.0;
				return Out;
			}

			const double RailSlopeDown = -RailTan.Z;
			const double SlopeAccel = Dot({0.0, 0.0, Body.GravityZCmPerSec2}, RailTan) * Config.GrindDownhillBoost;
			const double DriveAccel = -Input.Brake * 900.0;
			double BaseDrag = Config.GrindFrictionDecelCmPerSec2;
			if (RailSlopeDown > 0.04)
			{
				InOutState.GrindFlatDurationSec = std::max(0.0, InOutState.GrindFlatDurationSec - Dt * 2.0);
			}
			else
			{
				InOutState.GrindFlatDurationSec += Dt;
				const double FatigueExtra = std::max(0.0, InOutState.GrindFlatDurationSec - 0.75) * 95.0;
				BaseDrag = Config.GrindFlatFrictionDecelCmPerSec2 + FatigueExtra;
			}
			const double DragAccel =
			    BaseDrag + Config.AeroDragCoeff * 0.5 * InOutState.GrindSpeedCmPerSec * InOutState.GrindSpeedCmPerSec;

			InOutState.GrindSpeedCmPerSec =
			    ClampValue(InOutState.GrindSpeedCmPerSec + (SlopeAccel + DriveAccel - DragAccel) * Dt, 0.0,
			               Config.MaxSpeedCmPerSec);

			if (InOutState.GrindSpeedCmPerSec < Config.GrindStallSpeedCmPerSec && InOutState.GrindLockTimerSec <= 0.0)
			{
				// Flat/uphill speed starved out: boot player gently off the rail to stop infinite grind loops.
				const double SideSign = (std::fabs(Input.Steer) > 0.1) ? Input.Steer : 1.0;
				Out.LinearVelocityImpulseCmPerSec = Add(Scale(RailUp, 140.0), Scale(RailRight, SideSign * 180.0));

				InOutState.bIsGrinding = false;
				InOutState.ActiveGrindTrickId = 0;
				InOutState.Trick.bGrinding = false;
				InOutState.GrindFlatDurationSec = 0.0;
				InOutState.GrindCooldownSec = 0.85;
				InOutState.TimeSinceGroundedSec = Config.AirDebounceSec + 0.05;
				InOutState.bGrounded = false;
				InOutState.bEffectivelyAirborne = true;
				ResetGrindBalance(InOutState);
				ResetAirTrickCounters(InOutState.Trick);
				InOutState.Trick.bInAirTrick = true;

				Out.Events.push_back(
				    MakeTrickEvent(ETrickEventType::GrindEnd, InOutState.Trick, InOutState.bRidingSwitch));
				Out.Events.push_back(
				    MakeTrickEvent(ETrickEventType::AirborneStart, InOutState.Trick, InOutState.bRidingSwitch));
				Out.VisualBankAngleDeg = 0.0;
				return Out;
			}
			else
			{
				const double RailOffsetCm =
				    GrindSample.bPositionIsSurfaceTop ? Config.RailroadGrindClearanceCm : Config.GrindHeightOffsetCm;
				const DVec3 TargetPos = Add(GrindSample.SplinePosition, Scale(RailUp, RailOffsetCm));
				const DVec3 LatErr = ProjectOnPlane(Sub(TargetPos, Body.Position), RailTan);
				const double EffGrindStiffness = (InOutState.GrindLockTimerSec > 0.0)
				                                     ? (Config.GrindPositionStiffness * 2.0)
				                                     : Config.GrindPositionStiffness;

				Out.bApplyGrindVelocityTarget = true;
				Out.GrindVelocityTargetCmPerSec =
				    Add(Scale(RailTan, InOutState.GrindSpeedCmPerSec), Scale(LatErr, EffGrindStiffness));
				// Neutralize normal gravity while locked to rail so sled tracks spline height cleanly.
				Out.LinearAccelCmPerSec2 = {0.0, 0.0, -Body.GravityZCmPerSec2};

				InOutState.GrindLeanAngleDeg =
				    Config.bEnableGrindBalanceMeter
				        ? ClampValue(InOutState.GrindBalancePos * Config.GrindLeanMaxDeg, -45.0, 45.0)
				        : DampScalar(InOutState.GrindLeanAngleDeg, Input.Steer * Config.GrindLeanMaxDeg, Dt, 0.08);
				InOutState.VisualBankAngleDeg = InOutState.GrindLeanAngleDeg;
				Out.VisualBankAngleDeg = InOutState.VisualBankAngleDeg;

				// Align BoardFwd -> RailTan and BoardUp -> RailUp
				const DQuat FwdAlign = ShortestArcQuat(BoardFwd, RailTan);
				DVec3 FwdAxis;
				double FwdAng;
				QuatToAxisAngle(FwdAlign, FwdAxis, FwdAng);

				const DQuat UpAlign = ShortestArcQuat(BoardUp, RailUp);
				DVec3 UpAxis;
				double UpAng;
				QuatToAxisAngle(UpAlign, UpAxis, UpAng);

				const DVec3 AngGoal = Add(Scale(FwdAxis, FwdAng * 22.0), Scale(UpAxis, UpAng * 24.0));
				Out.AngularAccelRadPerSec2 = Sub(AngGoal, Scale(Body.AngularVelocityRadPerSec, 8.5));

				InOutState.Trick.CurrentGrindDistanceMeters += (InOutState.GrindSpeedCmPerSec * Dt) / 100.0;
				InOutState.Trick.CurrentGrindDurationSeconds += Dt;
				InOutState.SmoothedForwardSpeedCmPerSec = InOutState.GrindSpeedCmPerSec;
				return Out;
			}
		}
	}

	// Ground vs Air State (with Coyote Time + Debounce + instant vert-lip launch)
	bool bOllieLaunchedThisStep = false;
	bool bVertDropInThisStep = false;
	const DVec3 GroundN = InOutState.SmoothedGroundNormal;
	const bool bUpsideDownOnGround =
	    bRawGrounded && !bPrevAirborne && !bWasOnVert && !bQuickVertTau &&
	    IsSledUpsideDownOnGround(BoardUp, GroundN, InOutState.bOnVertRamp, InOutState.bInVertAir);

	// Ground Ollie or Self-Righting check
	const bool bCanUseGroundOllie = (bRawGrounded || InOutState.TimeSinceGroundedSec <= Config.CoyoteTimeSec);
	if (bUpsideDownOnGround && (Input.bSpaceHeld || Input.bSpaceJustPressed))
	{
		InOutState.bSelfRightingActive = true;
	}
	const bool bManualAirInput = (std::fabs(Input.Throttle) > 0.1) || (std::fabs(Input.Brake) > 0.1) ||
	                             (std::fabs(Input.Steer) > 0.1) || (std::fabs(Input.YawInputQE) > 0.1) ||
	                             Input.bBarrelRollHeld;
	if (InOutState.bSelfRightingActive && (Dot(BoardUp, WorldUp) > 0.85 || (bRawGrounded && !bUpsideDownOnGround) ||
	                                       (!bUpsideDownOnGround && bManualAirInput)))
	{
		InOutState.bSelfRightingActive = false;
	}

	if (bCanUseGroundOllie && !bUpsideDownOnGround && !InOutState.bIsWipedOut &&
	    !(InOutState.bOnVertRamp && !InOutState.bVertDescending && InOutState.VertCurveNormal.Z < 0.70) &&
	    Input.bSpaceJustPressed && InOutState.OllieCooldownSec <= 0.0)
	{
		Out.LinearVelocityImpulseCmPerSec = Scale(GroundN, Config.OllieUpVelCmPerSec);
		InOutState.OllieCooldownSec = Config.OllieCooldownSec;
		InOutState.TimeSinceGroundedSec = Config.AirDebounceSec + 0.02;
		InOutState.bGrounded = false;
		InOutState.bEffectivelyAirborne = true;
		ResetVertCurveTracking(InOutState);
		ResetVertApproachMemory(InOutState);
		InOutState.VertSpineTransferReadySec = 0.0;
		InOutState.bInVertAir = false;
		InOutState.VertAirTimerSec = 0.0;
		ResetGroundedMotionExtras(InOutState);
		SuppressLeanPump(InOutState);
		bOllieLaunchedThisStep = true;
		Out.Events.push_back(MakeTrickEvent(ETrickEventType::OlliePop, InOutState.Trick, InOutState.bRidingSwitch));
	}

	auto EmitPhase2VertLipLaunch = [&](double TrackedTotalSpd, double TrackedSideSpd)
	{
		const DVec3 BowlInward = SafeNormalize(InOutState.VertWallNormal, {1.0, 0.0, 0.0});
		const DVec3 WallSide = SafeNormalize(Cross(WorldUp, BowlInward), {0.0, 1.0, 0.0});
		const double TotalSpd = Length(Body.LinearVelocityCmPerSec);
		const double RefSpd = (TrackedTotalSpd > 1.0)
		                          ? std::min(TrackedTotalSpd, std::max(TotalSpd, InOutState.VertSpeedCmPerSec))
		                          : TotalSpd;
		if (Input.bLeanForwardHeld)
		{
			// Leaning forward (Shift) unlocks vert plane cleanly onto upper deck / spine transfer.
			const double SideSpd = ClampValue(TrackedSideSpd, -550.0, 550.0);
			const double OutSpd = ClampValue(std::max(RefSpd * 0.48, 260.0), 220.0, 720.0);
			const double UpSpd = ClampValue(std::max(RefSpd * 0.72, 260.0), 220.0, 1400.0);
			DVec3 TargetVel = Add(Add(Scale(BowlInward, -OutSpd), Scale(WallSide, SideSpd)), Scale(WorldUp, UpSpd));
			const double CapSpd = std::max(TotalSpd, RefSpd);
			const double TargetMag = Length(TargetVel);
			if (CapSpd > 1.0 && TargetMag > CapSpd)
			{
				TargetVel = Scale(TargetVel, CapSpd / TargetMag);
			}
			Out.bApplyVertVelocityTarget = true;
			Out.VertVelocityTargetCmPerSec = TargetVel;
			Out.bApplyVertAngularVelocityTarget = true;
			Out.VertAngularVelocityTargetRadPerSec = {};
			SuppressLeanPump(InOutState);
			InOutState.bSelfRightingActive = false;
			InOutState.bInVertAir = false;
			InOutState.bHasVertLipZ = false;
			InOutState.VertLipZ = 0.0;
			InOutState.VertAirTimerSec = 0.0;
			InOutState.VertSpineTransferReadySec = 1.8;
		}
		else
		{
			const double BaseLaunchSpd = (RefSpd > 1.0) ? std::min(TotalSpd, RefSpd) : TotalSpd;
			const double LaunchSpd = ClampValue(BaseLaunchSpd, 0.0, Config.MaxSpeedCmPerSec);
			const double TargetSide = ClampValue(TrackedSideSpd, -LaunchSpd, LaunchSpd);
			const double TargetUp = std::sqrt(std::max(0.0, LaunchSpd * LaunchSpd - TargetSide * TargetSide));
			if (TargetUp < 120.0)
			{
				InOutState.bSelfRightingActive = false;
				InOutState.bInVertAir = false;
				InOutState.bHasVertLipZ = false;
				InOutState.VertLipZ = 0.0;
				InOutState.VertAirTimerSec = 0.0;
				return;
			}
			Out.bApplyVertVelocityTarget = true;
			Out.VertVelocityTargetCmPerSec = Add(Scale(WorldUp, TargetUp), Scale(WallSide, TargetSide));
			Out.bApplyVertAngularVelocityTarget = true;
			Out.VertAngularVelocityTargetRadPerSec = {};
			InOutState.VertLipAnchorPos = Add(Body.Position, Scale(BowlInward, 35.0));
			InOutState.bHasVertLipZ = true;
			InOutState.VertLipZ = Body.Position.Z;
			InOutState.bSelfRightingActive = false;
			InOutState.bInVertAir = true;
			InOutState.VertAirTimerSec = 0.0;
		}
	};

	const bool bVertLipAirborneThisStep =
	    bWasOnVert && !bRawGrounded && bVertGateEnabled && (Body.LinearVelocityCmPerSec.Z > 100.0);
	if (bVertLipAirborneThisStep)
	{
		InOutState.TimeSinceGroundedSec = std::max(InOutState.TimeSinceGroundedSec, Config.AirDebounceSec + 0.02);
	}
	const bool bVertHasActiveWallHold =
	    InOutState.bOnVertRamp && bVertGateEnabled && !bAnyBlockedVertHit &&
	    (IsValidVertSlopeCandidate(EffCenterHit) || IsValidVertSlopeCandidate(EffAheadHit));
	if (!bOllieLaunchedThisStep)
	{
		InOutState.bEffectivelyAirborne = bVertLipAirborneThisStep || bAscendingVertAir ||
		                                  (!bRawGrounded && !bVertHasActiveWallHold &&
		                                   (bPrevAirborne || InOutState.TimeSinceGroundedSec > Config.AirDebounceSec));
	}

	if (!InOutState.bEffectivelyAirborne && bPrevAirborne)
	{
		// Phase 3: Butter-smooth re-entry catch onto QuarterPipe / concave vert transition (supports Shift spine transfers too)
		const bool bWasVertAir = bVertAirReadyForReentry;
		const bool bSavedHasLipZ = InOutState.bHasVertLipZ;
		const double SavedLipZ = InOutState.VertLipZ;
		const DVec3 PreLandBowlInward = SafeNormalize(InOutState.VertWallNormal, {1.0, 0.0, 0.0});
		const bool bDescendingSpineCatch =
		    !bAnyBlockedVertHit && (Body.LinearVelocityCmPerSec.Z < -120.0) &&
		    ((bAnyQuarterPipeHit && SteepestVertZ < 0.88) ||
		     (bAnyBuildableSlopeHit && SteepestVertZ < 0.78 &&
		      (InOutState.VertSpineTransferReadySec > 0.0 || Dot(GroundN, WorldUp) < 0.85)));
		const bool bReentryWallHit =
		    !bAnyBlockedVertHit &&
		    (bAnyQuarterPipeHit || (Dot(GroundN, InOutState.VertWallNormal) >= 0.20 && Dot(GroundN, WorldUp) < 0.85) ||
		     (bAnyBuildableSlopeHit && Dot(SteepestVertSurfaceN, InOutState.VertWallNormal) >= 0.20));
		const bool bVertDropInWall = bVertGateEnabled && ((bWasVertAir && bReentryWallHit) || bDescendingSpineCatch);
		const bool bShortQpBottomCatch = bVertGateEnabled && bWasVertAir && !bVertDropInWall && !bAnyBlockedVertHit &&
		                                 (!bSavedHasLipZ || Body.Position.Z < SavedLipZ - 80.0);

		const DVec3 CatchN = (bVertDropInWall && SteepestVertZ < 2.0 &&
		                      (bDescendingSpineCatch || bAnyQuarterPipeHit ||
		                       Dot(SteepestVertSurfaceN, InOutState.VertWallNormal) >= 0.20))
		                         ? SteepestVertSurfaceN
		                         : GroundN;
		const DVec3 LandVelTan = ProjectOnPlane(Body.LinearVelocityCmPerSec, CatchN);
		const double LandSpdTan = Length(LandVelTan);
		const DVec3 LandFwdTan = SafeNormalize(ProjectOnPlane(BoardFwd, CatchN), BoardFwd);
		const bool bPostLandSwitch = (LandSpdTan > 200.0) && (Dot(LandFwdTan, LandVelTan) < -80.0);
		const double OrigLandSpeed = Length(Body.LinearVelocityCmPerSec);

		bool bDidBail = false;
		if (!InOutState.bIsWipedOut && (InOutState.Trick.AirTimeSeconds >= 0.25 || bVertDropInWall))
		{
			const double LandDot = Dot(BoardUp, CatchN);
			const bool bHeldGrabIntoLanding = (InOutState.ActiveGrabTrickId != 0);
			const bool bUncaughtCartFlip = InOutState.bCartFlipUncaughtRisk;
			const bool bCleanAttitude =
			    bVertDropInWall
			        ? (LandDot >= 0.0)
			        : (bShortQpBottomCatch
			               ? ((LandDot >= 0.25) || (LandDot >= -0.15 && Dot(BoardUp, PreLandBowlInward) >= 0.20))
			               : (LandDot >= 0.72));
			ELandingQuality Quality = ELandingQuality::Bail;
			if (!bHeldGrabIntoLanding && !bUncaughtCartFlip && bCleanAttitude)
			{
				Quality = ELandingQuality::Clean;
			}
			else if (!bHeldGrabIntoLanding && !bUncaughtCartFlip && !bVertDropInWall && !bShortQpBottomCatch &&
			         LandDot >= 0.45)
			{
				Quality = ELandingQuality::Sketchy;
				Out.LinearVelocityImpulseCmPerSec = Scale(LandVelTan, -0.15);
			}
			if (Quality == ELandingQuality::Bail)
			{
				bDidBail = true;
				InOutState.bIsWipedOut = true;
				InOutState.WipeoutTimerSec = Config.WipeoutDurationSec;
				InOutState.bRidingSwitch = false;
			}
			else
			{
				if (LandSpdTan > 200.0)
				{
					InOutState.bRidingSwitch = bPostLandSwitch;
				}
				if (bVertDropInWall)
				{
					bVertDropInThisStep = true;
				}
				else if (bShortQpBottomCatch && Body.LinearVelocityCmPerSec.Z < -200.0 && OrigLandSpeed > 250.0)
				{
					const DVec3 BottomExitVel =
					    Add(Scale(PreLandBowlInward, ClampValue(OrigLandSpeed * 0.88, 250.0, Config.MaxSpeedCmPerSec)),
					        Scale(WorldUp, -15.0));
					Out.bApplyVertVelocityTarget = true;
					Out.VertVelocityTargetCmPerSec = BottomExitVel;
					Out.bApplyVertAngularVelocityTarget = true;
					Out.VertAngularVelocityTargetRadPerSec =
					    ComputeRolloutLevelAngVel(BoardUp, WorldUp, Body.AngularVelocityRadPerSec);
					InOutState.VertRolloutGraceSec = kVertRolloutGraceSec;
				}
			}
			InOutState.Trick.LastLanding = Quality;
			if (InOutState.Trick.AirTimeSeconds >= 0.25 || bDidBail)
			{
				Out.Events.push_back(
				    MakeTrickEvent(Quality == ELandingQuality::Bail ? ETrickEventType::Bailed : ETrickEventType::Landed,
				                   InOutState.Trick, InOutState.bRidingSwitch));
			}
		}
		else if (!InOutState.bIsWipedOut && LandSpdTan > 200.0)
		{
			InOutState.bRidingSwitch = bPostLandSwitch;
		}
		ResetAirTrickExtras(InOutState);
		ResetAirTrickCounters(InOutState.Trick);
		InOutState.AirTimeSec = 0.0;
		InOutState.VertSpineTransferReadySec = 0.0;
		if (bVertDropInThisStep)
		{
			InOutState.bSelfRightingActive = false;
			InOutState.SmoothedGroundNormal = CatchN;
			InOutState.VertCurveNormal = CatchN;
			InOutState.bOnVertRamp = true;
			InOutState.bVertDescending = true;
			InOutState.bHasVertLipZ = bSavedHasLipZ;
			InOutState.VertLipZ = bSavedHasLipZ ? SavedLipZ : 0.0;
			InOutState.VertDropInGraceSec = 0.28;
			InOutState.VertSpeedCmPerSec = ClampValue(OrigLandSpeed, 150.0, Config.MaxSpeedCmPerSec);
			const DVec3 CatchInward = SafeNormalize(DVec3{CatchN.X, CatchN.Y, 0.0}, InOutState.VertWallNormal);
			InOutState.VertWallNormal = CatchInward;
			const DVec3 CatchSide = SafeNormalize(Cross(WorldUp, CatchInward), {0.0, 1.0, 0.0});
			InOutState.VertSideSpeedCmPerSec =
			    ClampValue(Dot(Body.LinearVelocityCmPerSec, CatchSide), -0.98 * InOutState.VertSpeedCmPerSec,
			               0.98 * InOutState.VertSpeedCmPerSec);
			InOutState.VertSignedSpeedCmPerSec =
			    -std::sqrt(std::max(0.0, InOutState.VertSpeedCmPerSec * InOutState.VertSpeedCmPerSec -
			                                 InOutState.VertSideSpeedCmPerSec * InOutState.VertSideSpeedCmPerSec));
			InOutState.VertClimbPeakSteepnessZ = CatchN.Z;
		}
	}
	else if (InOutState.bEffectivelyAirborne && !bPrevAirborne)
	{
		ResetAirTrickCounters(InOutState.Trick);
		ResetGroundedMotionExtras(InOutState);
		InOutState.Trick.bInAirTrick = true;
		InOutState.AirTimeSec = 0.0;

		// Phase 2: Exact Lip Launch & THPS Vertical Plane Lock vs Shift Deck Air-Out.
		const bool bValidVertLipAngle = (Dot(GroundN, WorldUp) < 0.82) || (Body.LinearVelocityCmPerSec.Z > 220.0);
		if ((bWasOnVert || bVertLipAirborneThisStep) && bVertGateEnabled && !bOllieLaunchedThisStep &&
		    bValidVertLipAngle && Body.LinearVelocityCmPerSec.Z > 100.0)
		{
			const DVec3 BowlInward = SafeNormalize(InOutState.VertWallNormal, {1.0, 0.0, 0.0});
			const DVec3 WallSide = SafeNormalize(Cross(WorldUp, BowlInward), {0.0, 1.0, 0.0});
			const double TrackedSide = (std::fabs(InOutState.VertSignedSpeedCmPerSec) > 1.0)
			                               ? InOutState.VertSideSpeedCmPerSec
			                               : Dot(Body.LinearVelocityCmPerSec, WallSide);
			const double TrackedTotal = (std::fabs(InOutState.VertSignedSpeedCmPerSec) > 1.0)
			                                ? std::hypot(InOutState.VertSignedSpeedCmPerSec, TrackedSide)
			                                : Length(Body.LinearVelocityCmPerSec);
			EmitPhase2VertLipLaunch(TrackedTotal, TrackedSide);
		}
		else
		{
			InOutState.bInVertAir = false;
			InOutState.VertAirTimerSec = 0.0;
		}
		ResetVertCurveTracking(InOutState);

		Out.Events.push_back(
		    MakeTrickEvent(ETrickEventType::AirborneStart, InOutState.Trick, InOutState.bRidingSwitch));
	}

	// Update Lean Forward (Shift) pump state & smooth landing blend (Space cancels downforce until solid non-grazing landing).
	if (InOutState.bIsWipedOut || bUpsideDownOnGround)
	{
		ResetLeanPumpState(InOutState);
	}
	else if (!Input.bLeanForwardHeld)
	{
		InOutState.bLeanPumpSuppressed = false;
		InOutState.LeanPumpSolidGroundSec = 0.0;
		InOutState.LeanPumpBlend = MoveToward(InOutState.LeanPumpBlend, 0.0, Dt / 0.10);
	}
	else
	{
		const double VelNormalToGround = Dot(Body.LinearVelocityCmPerSec, GroundN);
		const bool bSolidTouchdown = bRawGrounded && !bOllieLaunchedThisStep && !bInOllieLiftoff &&
		                             (DriveableHits >= 2) && (Dot(GroundN, WorldUp) >= 0.45) &&
		                             (VelNormalToGround <= 140.0);
		if (bSolidTouchdown)
		{
			InOutState.LeanPumpSolidGroundSec += Dt;
			if (InOutState.LeanPumpSolidGroundSec >= 0.07)
			{
				InOutState.bLeanPumpSuppressed = false;
			}
		}
		else
		{
			InOutState.LeanPumpSolidGroundSec = 0.0;
		}
		InOutState.LeanPumpBlend =
		    InOutState.bLeanPumpSuppressed ? 0.0 : MoveToward(InOutState.LeanPumpBlend, 1.0, Dt / 0.14);
	}

	// --- Branch A: Grounded Carving, Stickiness, Vert Snap, Wipeout & Propulsion ---
	if (!InOutState.bEffectivelyAirborne)
	{
		ResetAirTrickExtras(InOutState);
		InOutState.ActiveGrindTrickId = 0;
		Out.LinearAccelCmPerSec2 = SuspensionLinearAccel;
		Out.AngularAccelRadPerSec2 = SuspensionAngularAccel;

		if (InOutState.bIsWipedOut)
		{
			ResetVertCurveTracking(InOutState);
			ResetVertApproachMemory(InOutState);
			InOutState.VertSpineTransferReadySec = 0.0;
			InOutState.bBladeCarveActive = false;
			InOutState.BladeSustainTimerSec = 0.0;
			InOutState.BladeEdgeBlend = DampScalar(InOutState.BladeEdgeBlend, 0.0, Dt, 0.18);
			InOutState.EdgeAngle = MoveToward(InOutState.EdgeAngle, 0.0, Config.EdgeFallRate * Dt);
			InOutState.VisualBankAngleDeg = 0.0;
			Out.VisualBankAngleDeg = 0.0;

			InOutState.WipeoutTimerSec = std::max(0.0, InOutState.WipeoutTimerSec - Dt);
			if (InOutState.WipeoutTimerSec < (Config.WipeoutDurationSec - 0.45) && Input.bSpaceJustPressed)
			{
				InOutState.WipeoutTimerSec = std::min(InOutState.WipeoutTimerSec, 0.45);
			}

			const DVec3 TanVel = ProjectOnPlane(Body.LinearVelocityCmPerSec, GroundN);
			Out.LinearAccelCmPerSec2 = Add(Out.LinearAccelCmPerSec2, Scale(TanVel, -SafeDampingGain(3.2, Dt)));

			// In the final 0.55s of a wipeout, right the sled back upright smoothly.
			if (InOutState.WipeoutTimerSec <= 0.55)
			{
				if (Dot(BoardUp, GroundN) < 0.25 && InOutState.OllieCooldownSec <= 0.0)
				{
					Out.LinearVelocityImpulseCmPerSec = Scale(GroundN, Config.SelfRightUpVelCmPerSec * 0.75);
					InOutState.OllieCooldownSec = Config.OllieCooldownSec;
				}
				const DQuat QRecover = ShortestArcQuat(BoardUp, GroundN);
				DVec3 RAxis;
				double RAng;
				QuatToAxisAngle(QRecover, RAxis, RAng);
				Out.AngularAccelRadPerSec2 = Sub(Scale(RAxis, RAng * Config.SelfRightTorqueAccel * 1.4),
				                                 Scale(Body.AngularVelocityRadPerSec, SafeDampingGain(6.0, Dt)));
			}

			if (InOutState.WipeoutTimerSec <= 0.0)
			{
				InOutState.bIsWipedOut = false;
			}
			return Out;
		}

		if (bUpsideDownOnGround && !bVertDropInThisStep)
		{
			InOutState.bBladeCarveActive = false;
			InOutState.BladeSustainTimerSec = 0.0;
			InOutState.BladeEdgeBlend = DampScalar(InOutState.BladeEdgeBlend, 0.0, Dt, 0.18);
			InOutState.EdgeAngle = MoveToward(InOutState.EdgeAngle, 0.0, Config.EdgeFallRate * Dt);
			InOutState.VisualBankAngleDeg = InOutState.EdgeAngle * Config.VisualCarveBankMaxDeg;
			Out.VisualBankAngleDeg = InOutState.VisualBankAngleDeg;

			const DVec3 TanVel = ProjectOnPlane(Body.LinearVelocityCmPerSec, GroundN);
			Out.LinearAccelCmPerSec2 = Add(Out.LinearAccelCmPerSec2, Scale(TanVel, -2.5));

			if (Input.bSpaceHeld || Input.bSpaceJustPressed)
			{
				if (Input.bSpaceJustPressed && InOutState.OllieCooldownSec <= 0.0)
				{
					Out.LinearVelocityImpulseCmPerSec = Scale(GroundN, Config.SelfRightUpVelCmPerSec);
					InOutState.OllieCooldownSec = Config.OllieCooldownSec;
				}
				const DQuat QRecover = ShortestArcQuat(BoardUp, GroundN);
				DVec3 RAxis;
				double RAng;
				QuatToAxisAngle(QRecover, RAxis, RAng);
				Out.AngularAccelRadPerSec2 =
				    Sub(Scale(RAxis, RAng * Config.SelfRightTorqueAccel), Scale(Body.AngularVelocityRadPerSec, 4.5));
			}
			return Out;
		}

		// Smooth EdgeAngle toward steering input
		const bool bIncreasingEdge =
		    (std::fabs(Input.Steer) > std::fabs(InOutState.EdgeAngle)) && ((Input.Steer * InOutState.EdgeAngle) >= 0.0);
		const double Rate = bIncreasingEdge ? Config.EdgeRiseRate : Config.EdgeFallRate;
		InOutState.EdgeAngle = MoveToward(InOutState.EdgeAngle, Input.Steer, Rate * Dt);

		// Build ground-plane basis
		DVec3 FwdTan = ProjectOnPlane(BoardFwd, GroundN);
		if (LengthSq(FwdTan) < 1e-6)
		{
			FwdTan = Cross(BoardRight, GroundN);
		}
		FwdTan = SafeNormalize(FwdTan, {1.0, 0.0, 0.0});
		const DVec3 RightTan = SafeNormalize(Cross(GroundN, FwdTan), BoardRight);

		const DVec3 VelTan = ProjectOnPlane(Body.LinearVelocityCmPerSec, GroundN);
		const double SpeedTan = Length(VelTan);
		const double VFwd = Dot(VelTan, FwdTan);
		const double VLat = Dot(VelTan, RightTan);

		// Phase 1: Concave Curve Detector + THPS Hover-Guided Quarter-Pipe Engine.
		// Preserves bOnVertRamp across brief seam gaps and exits smoothly at top coping (Phase 2) or flat/down-ramp floor (Phase 3).
		if (!InOutState.bOnVertRamp)
		{
			bool bQuarterPipeArm = false;
			bool bHomemadeConcaveArm = false;
			if (bVertGateEnabled && !bAnyBlockedVertHit && !bOllieLaunchedThisStep)
			{
				const DVec3 HorizVel{Body.LinearVelocityCmPerSec.X, Body.LinearVelocityCmPerSec.Y, 0.0};
				const double HorizSpd = Length(HorizVel);
				auto InspectCandidate = [&](const FSledGroundProbe& Cand, double MinClimbRatio, double MinClimbSpeed,
				                            DVec3& OutN, DVec3& OutUnitHorizN) -> bool
				{
					if (!Cand.bHit || !IsFiniteVec(Cand.HitNormal) || Cand.VertKind == EVertSurfaceKind::None ||
					    Cand.VertKind == EVertSurfaceKind::BlockedVert)
					{
						return false;
					}
					OutN = SafeNormalize(Cand.HitNormal, WorldUp);
					const DVec3 HorizN{OutN.X, OutN.Y, 0.0};
					if (LengthSq(HorizN) <= 0.01)
					{
						return false;
					}
					OutUnitHorizN = SafeNormalize(HorizN);
					const double IntoWallDot = (HorizSpd > 20.0) ? Dot(OutUnitHorizN, HorizVel) : 0.0;
					if (IntoWallDot > 0.05 * HorizSpd)
					{
						return false;
					}
					const DVec3 RawUpTan = ProjectOnPlane(WorldUp, OutN);
					if (LengthSq(RawUpTan) <= 1e-4)
					{
						return false;
					}
					const DVec3 UpTan = SafeNormalize(RawUpTan, Scale(OutUnitHorizN, -1.0));
					const double VelAlongUp = Dot(Body.LinearVelocityCmPerSec, UpTan);
					return (CurSpeed > 180.0) && (VelAlongUp >= MinClimbSpeed) &&
					       (VelAlongUp >= MinClimbRatio * CurSpeed);
				};

				auto ProcessSlopeProbe = [&](const FSledGroundProbe& Cand)
				{
					DVec3 N, UnitHorizN;
					if (!InspectCandidate(Cand, 0.60, 160.0, N, UnitHorizN))
					{
						return;
					}
					if (N.Z >= kVertSurfaceMinNormalZ && N.Z < 0.90)
					{
						if (Cand.VertKind == EVertSurfaceKind::QuarterPipe &&
						    (N.Z >= 0.35 || InOutState.VertApproachTimerSec > 0.0 || RefGroundN.Z <= 0.94))
						{
							bQuarterPipeArm = true;
						}
						else if (Cand.VertKind == EVertSurfaceKind::BuildableSurface && CurSpeed > 220.0 &&
						         N.Z >= 0.22 && N.Z < 0.62 && InOutState.VertApproachTimerSec > 0.0 &&
						         InOutState.VertApproachMinZ <= 0.94 &&
						         (InOutState.VertApproachMinZ <= 0.78 || Dot(N, RefGroundN) >= 0.65) &&
						         Dot(UnitHorizN, InOutState.VertApproachInwardDir) > 0.55)
						{
							bHomemadeConcaveArm = true;
						}
					}
				};
				ProcessSlopeProbe(EffCenterHit);
				for (int32_t i = 0; i < 4; ++i)
				{
					ProcessSlopeProbe(Probes[i]);
				}

				// Record intermediate slope memory (20..50 deg, 0.64 <= N.Z <= 0.94) AFTER arming so straight ramps/walls never self-arm.
				if (!bQuarterPipeArm && !bHomemadeConcaveArm && CurSpeed > 220.0)
				{
					auto RecordApproach = [&](const FSledGroundProbe& Cand)
					{
						if (Cand.VertKind != EVertSurfaceKind::BuildableSurface)
						{
							return;
						}
						DVec3 N, UnitHorizN;
						if (!InspectCandidate(Cand, 0.50, 180.0, N, UnitHorizN) || N.Z < 0.64 || N.Z > 0.94)
						{
							return;
						}
						const bool bSameDir = (InOutState.VertApproachTimerSec > 0.0) &&
						                      (Dot(UnitHorizN, InOutState.VertApproachInwardDir) > 0.50);
						InOutState.VertApproachTimerSec = 0.45;
						InOutState.VertApproachInwardDir = UnitHorizN;
						InOutState.VertApproachMinZ = bSameDir ? std::min(InOutState.VertApproachMinZ, N.Z) : N.Z;
					};
					RecordApproach(EffCenterHit);
					RecordApproach(EffAheadHit);
					for (int32_t i = 0; i < 4; ++i)
					{
						RecordApproach(Probes[i]);
					}
				}
			}

			InOutState.bOnVertRamp = bVertDropInThisStep || (bQuarterPipeArm || bHomemadeConcaveArm);
			if (InOutState.bOnVertRamp)
			{
				InOutState.bSelfRightingActive = false;
				InOutState.VertRolloutGraceSec = 0.0;
			}
			if (InOutState.bOnVertRamp && !bVertDropInThisStep)
			{
				InOutState.bHasVertLipZ = false;
				InOutState.VertLipZ = 0.0;
			}
		}
		else
		{
			if (!bVertGateEnabled || bAnyBlockedVertHit)
			{
				ResetVertCurveTracking(InOutState);
				InOutState.bHasVertLipZ = false;
				InOutState.VertLipZ = 0.0;
			}
		}

		if (InOutState.bOnVertRamp)
		{
			const bool bCenterVertValid = IsValidVertSlopeCandidate(EffCenterHit);
			const bool bAheadRawVertValid = IsValidVertSlopeCandidate(EffAheadHit);

			// First tick entering vert ramp (or legacy state setup where VertCurveNormal was not initialized yet)
			const bool bNeedsVertInit =
			    !bWasOnVert || (!bVertDropInThisStep && InOutState.VertClimbPeakSteepnessZ > 0.99 &&
			                    std::fabs(InOutState.VertSignedSpeedCmPerSec) < 1.0 && CurSpeed > 1.0);
			if (bNeedsVertInit && !bVertDropInThisStep)
			{
				const DVec3 InitN = (SteepestVertZ < 2.0) ? SteepestVertSurfaceN
				                                          : (bCenterVertValid ? EffCenterHit.HitNormal : GroundN);
				const DVec3 InitHorizN{InitN.X, InitN.Y, 0.0};
				if (LengthSq(InitHorizN) > 0.01)
				{
					InOutState.VertWallNormal = SafeNormalize(InitHorizN, InOutState.VertWallNormal);
				}
				InOutState.VertCurveNormal = SafeNormalize(InitN, GroundN);
				const DVec3 InitInward = SafeNormalize(InOutState.VertWallNormal, {1.0, 0.0, 0.0});
				const DVec3 HorizVel{Body.LinearVelocityCmPerSec.X, Body.LinearVelocityCmPerSec.Y, 0.0};
				const bool bMovingIntoWallHoriz = Dot(InitInward, HorizVel) < -0.15 * Length(HorizVel);
				InOutState.bVertDescending = !bMovingIntoWallHoriz && (Body.LinearVelocityCmPerSec.Z < -120.0);
				const double EntrySpd = ClampValue(Length(Body.LinearVelocityCmPerSec), 0.0, Config.MaxSpeedCmPerSec);
				const DVec3 InitSide = SafeNormalize(Cross(WorldUp, InitInward), RightTan);
				InOutState.VertSideSpeedCmPerSec =
				    ClampValue(Dot(Body.LinearVelocityCmPerSec, InitSide), -0.98 * EntrySpd, 0.98 * EntrySpd);
				const double UpMag = std::sqrt(std::max(
				    0.0, EntrySpd * EntrySpd - InOutState.VertSideSpeedCmPerSec * InOutState.VertSideSpeedCmPerSec));
				InOutState.VertSignedSpeedCmPerSec = InOutState.bVertDescending ? -UpMag : UpMag;
				InOutState.VertSpeedCmPerSec = EntrySpd;
				InOutState.VertClimbPeakSteepnessZ = InOutState.VertCurveNormal.Z;
			}

			if (InOutState.bHasVertLipZ && Body.Position.Z < (InOutState.VertLipZ - 80.0))
			{
				InOutState.bHasVertLipZ = false;
				InOutState.VertLipZ = 0.0;
			}

			// Ignore flat top-deck coping hits while climbing upward near the steep top, or while descending near launch lip height.
			const bool bClimbingUpward = !InOutState.bVertDescending && (Body.LinearVelocityCmPerSec.Z > 40.0) &&
			                             (InOutState.VertSignedSpeedCmPerSec > 80.0);
			const bool bDescendNearLip = InOutState.bVertDescending && InOutState.bHasVertLipZ &&
			                             (Body.Position.Z > (InOutState.VertLipZ - 55.0));
			const bool bIgnoreCenterTopDeck =
			    bCenterVertValid &&
			    ((bClimbingUpward && InOutState.VertClimbPeakSteepnessZ < 0.58 && EffCenterHit.HitNormal.Z > 0.72) ||
			     (bDescendNearLip && EffCenterHit.HitNormal.Z > 0.86));
			const bool bIgnoreAheadTopDeck =
			    bAheadRawVertValid &&
			    ((bClimbingUpward && InOutState.VertClimbPeakSteepnessZ < 0.58 && EffAheadHit.HitNormal.Z > 0.72) ||
			     (bDescendNearLip && EffAheadHit.HitNormal.Z > 0.86));
			const bool bCenterOk = bCenterVertValid && !bIgnoreCenterTopDeck;
			const bool bAheadOk = bAheadRawVertValid && !bIgnoreAheadTopDeck;

			// Exact Lip Launch Check while climbing: fire Phase 2 immediately when lookahead clears the lip or all probes lose the wall.
			const bool bAheadClearedLip = bHasDedicatedVertProbe && (!EffAheadHit.bHit || bIgnoreAheadTopDeck) &&
			                              (InOutState.VertClimbPeakSteepnessZ < 0.58) &&
			                              (InOutState.VertSignedSpeedCmPerSec > 150.0);
			const bool bAllProbesLostLip =
			    !bRawGrounded && !bCenterOk &&
			    (Body.LinearVelocityCmPerSec.Z > 100.0 || InOutState.VertClimbPeakSteepnessZ < 0.58);

			if (!InOutState.bVertDescending && (bAheadClearedLip || bAllProbesLostLip))
			{
				const double LaunchTotalSpd =
				    std::hypot(InOutState.VertSignedSpeedCmPerSec, InOutState.VertSideSpeedCmPerSec);
				EmitPhase2VertLipLaunch(LaunchTotalSpd, InOutState.VertSideSpeedCmPerSec);
				ResetAirTrickCounters(InOutState.Trick);
				ResetGroundedMotionExtras(InOutState);
				if (InOutState.bInVertAir || Out.bApplyVertVelocityTarget)
				{
					InOutState.Trick.bInAirTrick = true;
					InOutState.AirTimeSec = 0.0;
					InOutState.bGrounded = false;
					InOutState.bEffectivelyAirborne = true;
					InOutState.TimeSinceGroundedSec =
					    std::max(InOutState.TimeSinceGroundedSec, Config.AirDebounceSec + 0.05);
					Out.Events.push_back(
					    MakeTrickEvent(ETrickEventType::AirborneStart, InOutState.Trick, InOutState.bRidingSwitch));
				}
				ResetVertCurveTracking(InOutState);
				return Out;
			}

			// Direction-aware normal selection (steepest while climbing; center-anchored with gentle crease blend while descending).
			DVec3 TargetCurveN = InOutState.VertCurveNormal;
			bool bHaveCurveTarget = false;
			if (bCenterOk && bAheadOk)
			{
				if (!InOutState.bVertDescending)
				{
					TargetCurveN = (EffAheadHit.HitNormal.Z < EffCenterHit.HitNormal.Z)
					                   ? SafeNormalize(Add(Scale(EffCenterHit.HitNormal, 0.72),
					                                       Scale(EffAheadHit.HitNormal, 0.28)),
					                                   EffCenterHit.HitNormal)
					                   : EffCenterHit.HitNormal;
				}
				else if (EffAheadHit.HitNormal.Z > EffCenterHit.HitNormal.Z)
				{
					const double DropRemainCm = std::max(0.0, EffCenterHit.HitPoint.Z - EffAheadHit.HitPoint.Z);
					const double AheadVelBlend = 0.30 * ClampValue(1.0 - DropRemainCm / 32.0, 0.0, 1.0);
					TargetCurveN = SafeNormalize(Add(Scale(EffCenterHit.HitNormal, 1.0 - AheadVelBlend),
					                                 Scale(EffAheadHit.HitNormal, AheadVelBlend)),
					                             EffCenterHit.HitNormal);
				}
				else
				{
					TargetCurveN = EffCenterHit.HitNormal;
				}
				bHaveCurveTarget = true;
			}
			else if (bCenterOk)
			{
				TargetCurveN = EffCenterHit.HitNormal;
				bHaveCurveTarget = true;
			}
			else if (bAheadOk)
			{
				TargetCurveN = EffAheadHit.HitNormal;
				bHaveCurveTarget = true;
			}
			else if (bRawGrounded)
			{
				TargetCurveN = RawGroundNormal;
				bHaveCurveTarget = true;
			}

			if (bHaveCurveTarget)
			{
				if (bClimbingUpward)
				{
					// Monotonic clamp prevents rear probes or coping bevels from flattening the wall mid-climb.
					if (TargetCurveN.Z > InOutState.VertClimbPeakSteepnessZ + 0.08)
					{
						TargetCurveN = InOutState.VertCurveNormal;
					}
					else
					{
						InOutState.VertClimbPeakSteepnessZ =
						    std::min(InOutState.VertClimbPeakSteepnessZ, TargetCurveN.Z);
					}
				}
				InOutState.VertCurveNormal = SafeNormalize(
				    DampVec3(InOutState.VertCurveNormal, TargetCurveN, Dt, InOutState.bVertDescending ? 0.012 : 0.010),
				    WorldUp);
				InOutState.SmoothedGroundNormal = InOutState.VertCurveNormal;
			}

			const DVec3 CurveN =
			    (bHaveCurveTarget && !bClimbingUpward && bCenterOk &&
			     EffCenterHit.HitNormal.Z >= kVertSurfaceMaxNormalZ && Body.LinearVelocityCmPerSec.Z <= 60.0)
			        ? EffCenterHit.HitNormal
			        : SafeNormalize(InOutState.VertCurveNormal, GroundN);
			const DVec3 WallSrcN = (bCenterOk && EffCenterHit.HitNormal.Z < kVertSurfaceMaxNormalZ)
			                           ? EffCenterHit.HitNormal
			                           : ((SteepestVertZ < kVertSurfaceMaxNormalZ) ? SteepestVertSurfaceN : CurveN);
			const DVec3 HorizN{WallSrcN.X, WallSrcN.Y, 0.0};
			if (LengthSq(HorizN) > 0.01 && WallSrcN.Z < 0.88 &&
			    Dot(SafeNormalize(HorizN), SafeNormalize(InOutState.VertWallNormal, {1.0, 0.0, 0.0})) > 0.35)
			{
				InOutState.VertWallNormal = SafeNormalize(
				    DampVec3(InOutState.VertWallNormal, SafeNormalize(HorizN), Dt, 0.02), InOutState.VertWallNormal);
			}
			const DVec3 BowlInward = SafeNormalize(InOutState.VertWallNormal, {1.0, 0.0, 0.0});
			const DVec3 WallSide = SafeNormalize(Cross(WorldUp, BowlInward), RightTan);
			const DVec3 RawUpTan = ProjectOnPlane(WorldUp, CurveN);
			const DVec3 CurveUpTan = (LengthSq(RawUpTan) > 1e-4) ? SafeNormalize(RawUpTan, Scale(BowlInward, -1.0))
			                                                     : Scale(BowlInward, -1.0);

			// Integrate internal energy-conserved curve speed so Chaos polygon seams never steal momentum.
			const double GravAlongUp = Dot({0.0, 0.0, Body.GravityZCmPerSec2}, CurveUpTan);
			const double PumpAccel =
			    (InOutState.bVertDescending && (Input.Throttle > 0.1 || Input.bLeanForwardHeld)) ? -200.0 : 0.0;
			InOutState.VertSignedSpeedCmPerSec += (GravAlongUp + PumpAccel) * Dt;
			if (!InOutState.bVertDescending && InOutState.VertSignedSpeedCmPerSec < -10.0)
			{
				InOutState.bVertDescending = true;
			}
			const double PreSteerSpd = std::hypot(InOutState.VertSignedSpeedCmPerSec, InOutState.VertSideSpeedCmPerSec);
			if (std::fabs(Input.Steer) > 0.05 && PreSteerSpd > 1.0)
			{
				const double MaxSideVel = 0.98 * PreSteerSpd;
				InOutState.VertSideSpeedCmPerSec =
				    ClampValue(InOutState.VertSideSpeedCmPerSec + Input.Steer * 360.0 * Dt, -MaxSideVel, MaxSideVel);
				const double NewSignedMag =
				    std::sqrt(std::max(0.0, PreSteerSpd * PreSteerSpd -
				                                InOutState.VertSideSpeedCmPerSec * InOutState.VertSideSpeedCmPerSec));
				InOutState.VertSignedSpeedCmPerSec =
				    (InOutState.VertSignedSpeedCmPerSec >= 0.0) ? NewSignedMag : -NewSignedMag;
			}
			InOutState.VertSpeedCmPerSec =
			    ClampValue(std::hypot(InOutState.VertSignedSpeedCmPerSec, InOutState.VertSideSpeedCmPerSec), 0.0,
			               Config.MaxSpeedCmPerSec);

			// Also allow exiting cleanly when descending onto a straight planar down-ramp (<= 31 deg, N.Z >= 0.85, zero curvature for > 0.20s).
			const bool bOnSteadyDownSlope = InOutState.bVertDescending && !bVertDropInThisStep &&
			                                !InOutState.bHasVertLipZ && bCenterOk && bAheadOk &&
			                                (EffCenterHit.HitNormal.Z >= 0.85) &&
			                                (std::fabs(EffAheadHit.HitNormal.Z - EffCenterHit.HitNormal.Z) < 0.008);
			InOutState.VertStableDescentRampSec = bOnSteadyDownSlope ? (InOutState.VertStableDescentRampSec + Dt) : 0.0;

			// Phase 3: Smooth horizontal/tangent rollout handoff once center reaches the flat floor (Normal.Z >= kVertSurfaceMaxNormalZ) or steady down-ramp below the lip.
			const bool bCenterAtFlatFloor = bCenterOk
			                                    ? (EffCenterHit.HitNormal.Z >= kVertSurfaceMaxNormalZ)
			                                    : (bAheadOk && (EffAheadHit.HitNormal.Z >= kVertSurfaceMaxNormalZ) &&
			                                       (CurveN.Z >= kVertSurfaceMaxNormalZ));
			const bool bBelowLaunchLip = !InOutState.bVertDescending || !InOutState.bHasVertLipZ ||
			                             (Body.Position.Z < InOutState.VertLipZ - 80.0);
			const bool bReachedFlatBottom =
			    !bNeedsVertInit && bBelowLaunchLip &&
			    (((CurveN.Z >= 0.98) && bCenterAtFlatFloor &&
			      (InOutState.bVertDescending || (!bVertDropInThisStep && Body.LinearVelocityCmPerSec.Z <= 60.0))) ||
			     (InOutState.VertStableDescentRampSec >= 0.20));
			const double BaseBodyRestOffsetCm = std::max(4.0, Config.RestHeightCm - kChassisOriginOffsetCm);
			if (bReachedFlatBottom)
			{
				const double RolloutForwardMag = std::fabs(InOutState.VertSignedSpeedCmPerSec);
				const bool bWasDescendingExit = InOutState.bVertDescending;
				InOutState.bHasVertLipZ = false;
				InOutState.VertLipZ = 0.0;
				if (bWasDescendingExit)
				{
					InOutState.VertRolloutGraceSec = kVertRolloutGraceSec;
				}
				if (bWasDescendingExit && RolloutForwardMag > 120.0)
				{
					const DVec3 ExitFloorN = (CurveN.Z < 0.98) ? CurveN : WorldUp;
					const DVec3 DownExitTan =
					    (CurveN.Z < 0.98) ? SafeNormalize(Scale(CurveUpTan, -1.0), BowlInward) : BowlInward;
					double SettleNormalVel = bCenterOk ? 0.0 : -15.0;
					if (bCenterOk)
					{
						const DVec3 CenterN = SafeNormalize(EffCenterHit.HitNormal, ExitFloorN);
						const double HeightAboveCenter = Dot(Sub(Body.Position, EffCenterHit.HitPoint), CenterN);
						if (HeightAboveCenter > BaseBodyRestOffsetCm + 1.0)
						{
							const double ExcessHeight = HeightAboveCenter - BaseBodyRestOffsetCm;
							SettleNormalVel = -ClampValue(ExcessHeight * 12.0, 15.0, 220.0);
						}
					}
					const DVec3 ExitVel = Add(
					    Add(Scale(DownExitTan, RolloutForwardMag), Scale(WallSide, InOutState.VertSideSpeedCmPerSec)),
					    Scale(ExitFloorN, SettleNormalVel));
					Out.bApplyVertVelocityTarget = true;
					Out.VertVelocityTargetCmPerSec = ExitVel;
					Out.bApplyVertAngularVelocityTarget = true;
					Out.VertAngularVelocityTargetRadPerSec =
					    ComputeRolloutLevelAngVel(BoardUp, ExitFloorN, Body.AngularVelocityRadPerSec);
					Out.LinearAccelCmPerSec2 = {};
					Out.AngularAccelRadPerSec2 = {};
					InOutState.SmoothedGroundNormal = ExitFloorN;
					InOutState.SmoothedForwardSpeedCmPerSec = RolloutForwardMag;
					ResetVertCurveTracking(InOutState);
					return Out;
				}
				ResetVertCurveTracking(InOutState);
			}
			else if (!bNeedsVertInit && !InOutState.bVertDescending && CurveN.Z > 0.65 &&
			         InOutState.VertSpeedCmPerSec > 100.0 &&
			         std::fabs(InOutState.VertSideSpeedCmPerSec) > 0.85 * InOutState.VertSpeedCmPerSec)
			{
				// Rider steered mostly along the apron/edge: release back to normal grounded carving cleanly.
				ResetVertCurveTracking(InOutState);
			}
			else
			{
				const double SteepBlend = ClampValue((0.90 - CurveN.Z) / 0.40, 0.0, 1.0);
				// Body.Position sits ~35 cm below suspension probe anchors, so flat rest offset is (RestHeightCm - 35),
				// rising smoothly by +14 cm on steep vert curves to clear tight 4m QuarterPipe facets without bumper snag.
				const double VertHoverCm = BaseBodyRestOffsetCm + 14.0 * SteepBlend;
				const DVec3 TanMoveVel = Add(Scale(CurveUpTan, InOutState.VertSignedSpeedCmPerSec),
				                             Scale(WallSide, InOutState.VertSideSpeedCmPerSec));
				double NormalCorrVel = 0.0;
				if (bCenterOk)
				{
					// Measure height relative to EffCenterHit.HitNormal so GT->PT probe lag behind the sled never projects onto a flattened CurveN as phantom lift.
					const DVec3 CenterN = SafeNormalize(EffCenterHit.HitNormal, CurveN);
					const double SignedHeightAbovePlane = Dot(Sub(Body.Position, EffCenterHit.HitPoint), CenterN);
					const double NormalErr = VertHoverCm - SignedHeightAbovePlane;
					const double MaxUpCorr =
					    (InOutState.VertDropInGraceSec > 0.0)
					        ? 450.0
					        : (InOutState.bVertDescending ? (CurveN.Z > 0.80 ? 110.0 : 220.0) : 180.0);
					const double MaxDownCorr =
					    (InOutState.VertDropInGraceSec > 0.0) ? 550.0 : (InOutState.bVertDescending ? 420.0 : 320.0);
					const double CorrGain =
					    (InOutState.bVertDescending && NormalErr > 0.0 && CurveN.Z > 0.80) ? 10.0 : 16.0;
					NormalCorrVel = ClampValue(NormalErr * CorrGain, -MaxDownCorr, MaxUpCorr);
				}

				DVec3 VertTargetVel = Add(TanMoveVel, Scale(CurveN, NormalCorrVel));
				if (InOutState.bVertDescending && CurveN.Z > 0.75 && VertTargetVel.Z > 25.0)
				{
					VertTargetVel.Z = 25.0;
				}
				Out.bApplyVertVelocityTarget = true;
				Out.VertVelocityTargetCmPerSec = VertTargetVel;
				Out.LinearAccelCmPerSec2 = {0.0, 0.0, -Body.GravityZCmPerSec2};

				const double TanMoveSpd = Length(TanMoveVel);
				const DVec3 CurveFwdTan = SafeNormalize(ProjectOnPlane(BoardFwd, CurveN), FwdTan);
				if (TanMoveSpd > 180.0)
				{
					const double CurTravelCheck =
					    InOutState.bRidingSwitch ? -Dot(CurveFwdTan, TanMoveVel) : Dot(CurveFwdTan, TanMoveVel);
					if (CurTravelCheck < -0.35 * TanMoveSpd)
					{
						InOutState.bRidingSwitch = !InOutState.bRidingSwitch;
					}
				}
				const double VertTravelSign = InOutState.bRidingSwitch ? -1.0 : 1.0;
				const DVec3 ActiveCurveNose = Scale(CurveFwdTan, VertTravelSign);
				const DVec3 DesiredCurveDir =
				    (TanMoveSpd > 60.0) ? SafeNormalize(TanMoveVel, ActiveCurveNose) : ActiveCurveNose;
				const double VertYawErr = std::atan2(Dot(Cross(ActiveCurveNose, DesiredCurveDir), CurveN),
				                                     Dot(ActiveCurveNose, DesiredCurveDir));
				const double VertTargetYawRate = ClampValue(VertYawErr * 7.5, -6.0, 6.0);

				DVec3 AttitudeCurveN = CurveN;
				if (InOutState.bVertDescending && bCenterOk && bAheadOk &&
				    EffAheadHit.HitNormal.Z > EffCenterHit.HitNormal.Z)
				{
					const double DropAheadCm = std::max(0.0, EffCenterHit.HitPoint.Z - EffAheadHit.HitPoint.Z);
					const double PitchPreLevelBlend = 0.55 * ClampValue(1.0 - DropAheadCm / 65.0, 0.15, 1.0);
					AttitudeCurveN = SafeNormalize(
					    Add(Scale(CurveN, 1.0 - PitchPreLevelBlend), Scale(EffAheadHit.HitNormal, PitchPreLevelBlend)),
					    CurveN);
				}
				const DQuat QAlign = ShortestArcQuat(BoardUp, AttitudeCurveN);
				DVec3 AlignAxis;
				double AlignAngle;
				QuatToAxisAngle(QAlign, AlignAxis, AlignAngle);
				const double TiltRateMag = ClampValue(AlignAngle * 14.0, 0.0, 12.0);
				Out.bApplyVertAngularVelocityTarget = true;
				Out.VertAngularVelocityTargetRadPerSec =
				    Add(Scale(AlignAxis, TiltRateMag), Scale(CurveN, VertTargetYawRate));
				Out.AngularAccelRadPerSec2 = {};

				InOutState.VertLipAnchorPos = Body.Position;
				if (!InOutState.bVertDescending)
				{
					InOutState.VertLipZ = Body.Position.Z;
				}
				InOutState.SmoothedForwardSpeedCmPerSec =
				    DampScalar(InOutState.SmoothedForwardSpeedCmPerSec, Dot(TanMoveVel, CurveFwdTan), Dt, 0.05);
				InOutState.SmoothedSlipAngleDeg = 0.0;
				InOutState.VisualBankAngleDeg = Input.Steer * Config.BladeVisualBankMaxDeg * 0.65 * VertTravelSign;
				Out.VisualBankAngleDeg = InOutState.VisualBankAngleDeg;
				return Out;
			}
		}
		else
		{
			if (InOutState.VertRolloutGraceSec > 0.0 && Dot(GroundN, WorldUp) < 0.85)
			{
				InOutState.VertRolloutGraceSec = 0.0;
			}
			const bool bInVertRollout = (InOutState.VertRolloutGraceSec > 0.0) && (Dot(GroundN, WorldUp) >= 0.85);
			const int32_t MinStickHits = bInVertRollout ? 1 : 2;
			if (bRawGrounded && !bInOllieLiftoff && !Input.bSpaceJustPressed && (Dot(GroundN, WorldUp) >= 0.58) &&
			    (DriveableHits >= MinStickHits))
			{
				// Ground stickiness hugs small seams and gentle humps without damping real ramp launches;
				// holding Shift (Lean Forward) amplifies downward suction and hump absorption cleanly.
				const double LeanScale = ClampValue(InOutState.LeanPumpBlend, 0.0, 1.0) * Config.LeanPumpStrength;
				const double StickAccel =
				    Config.GroundStickiness * (1.0 + 1.15 * LeanScale) * ClampValue(SpeedTan * 0.40, 0.0, 1300.0);
				Out.LinearAccelCmPerSec2 = Add(Out.LinearAccelCmPerSec2, Scale(GroundN, -StickAccel));
				const double VelUpN = Dot(Body.LinearVelocityCmPerSec, GroundN);
				if (bInVertRollout && VelUpN > 15.0)
				{
					Out.LinearVelocityImpulseCmPerSec =
					    Add(Out.LinearVelocityImpulseCmPerSec, Scale(GroundN, -(VelUpN - 5.0)));
				}
				const double MaxDampVelUp = 240.0 + 300.0 * ClampValue(InOutState.LeanPumpBlend, 0.0, 1.0);
				if (VelUpN > 25.0 && VelUpN < MaxDampVelUp && Dot(GroundN, RefGroundN) > 0.90)
				{
					const double DampStrength = 6.0 * Config.GroundStickiness + 8.0 * LeanScale;
					Out.LinearAccelCmPerSec2 =
					    Add(Out.LinearAccelCmPerSec2, Scale(GroundN, -VelUpN * SafeDampingGain(DampStrength, Dt)));
				}
			}
		}

		InOutState.SmoothedForwardSpeedCmPerSec = DampScalar(InOutState.SmoothedForwardSpeedCmPerSec, VFwd, Dt, 0.05);

		// Ground Revert trigger (LMB hold + circular mouse motion): whips 180 deg into Switch or Regular stance.
		if (!InOutState.bRevertActive && InOutState.RevertCooldownSec <= 0.0 && Input.RequestedRevertDir != 0)
		{
			InOutState.bRidingSwitch = !InOutState.bRidingSwitch;
			InOutState.bRevertActive = true;
			InOutState.RevertTimerSec = 0.34;
			InOutState.RevertDirection = (Input.RequestedRevertDir > 0) ? 1.0 : -1.0;
			InOutState.RevertCooldownSec = 0.60;
			InOutState.RevertStartForward = FwdTan;
			InOutState.ReverseHoldTimerSec = 0.0;
			Out.Events.push_back(MakeTrickEvent(ETrickEventType::Revert, InOutState.Trick, InOutState.bRidingSwitch));
		}

		// Unified stance tracking: bRidingSwitch is the single source of truth with high-speed hysteresis so low speeds never oscillate.
		if (!InOutState.bRevertActive && SpeedTan > 320.0)
		{
			const double TravelCheck = InOutState.bRidingSwitch ? -VFwd : VFwd;
			const bool bSlowReverseCoast =
			    (TravelCheck <= 20.0) && (SpeedTan <= Config.ReverseMaxSpeedCmPerSec + 100.0);
			const bool bDeliberateSwitchReverse = (Input.Brake > 0.05) && bSlowReverseCoast;
			if (!InOutState.bRidingSwitch && !bSlowReverseCoast && VFwd < -260.0)
			{
				InOutState.bRidingSwitch = true;
			}
			else if (InOutState.bRidingSwitch && !bDeliberateSwitchReverse && VFwd > 260.0)
			{
				InOutState.bRidingSwitch = false;
			}
		}

		const double TravelSign = InOutState.bRidingSwitch ? -1.0 : 1.0;
		const DVec3 ActiveTravelNose = Scale(FwdTan, TravelSign);
		const double VTravel = VFwd * TravelSign;
		const bool bMovingInFlow = !InOutState.bRevertActive && (SpeedTan > 120.0) && (VTravel > 40.0);
		const bool bPowerSlash = bMovingInFlow && (Input.Brake > 0.1) && (std::fabs(InOutState.EdgeAngle) > 0.15);

		// Strategic Always-On Blade Carve: leaning onto the side blade cuts friction & boosts speed,
		// with a brief sustain bridge across edge-to-edge S-carve transitions.
		const bool bActivelyBladeCarving = bMovingInFlow && !bPowerSlash &&
		                                   (std::fabs(InOutState.EdgeAngle) >= Config.BladeEdgeMinThreshold) &&
		                                   (SpeedTan > 300.0);
		if (bActivelyBladeCarving)
		{
			InOutState.BladeSustainTimerSec = Config.BladeSustainSec;
		}
		else if (bMovingInFlow && !bPowerSlash && (SpeedTan > 300.0))
		{
			InOutState.BladeSustainTimerSec = std::max(0.0, InOutState.BladeSustainTimerSec - Dt);
		}
		else
		{
			InOutState.BladeSustainTimerSec = 0.0;
		}

		const bool bBladeActive = (InOutState.BladeSustainTimerSec > 0.0);
		InOutState.bBladeCarveActive = bBladeActive;
		InOutState.BladeEdgeBlend =
		    DampScalar(InOutState.BladeEdgeBlend, bBladeActive ? 1.0 : 0.0, Dt, bBladeActive ? 0.14 : 0.22);

		const double ActiveBankMax =
		    Config.VisualCarveBankMaxDeg +
		    (Config.BladeVisualBankMaxDeg - Config.VisualCarveBankMaxDeg) * InOutState.BladeEdgeBlend;
		InOutState.VisualBankAngleDeg = InOutState.EdgeAngle * ActiveBankMax * (bPowerSlash ? 1.15 : 1.0) * TravelSign;
		Out.VisualBankAngleDeg = InOutState.VisualBankAngleDeg;

		// Downhill slope boost (adds beyond real gravity when descending; Blade Carve & Lean Forward boost speed)
		const DVec3 GravityTan = ProjectOnPlane({0.0, 0.0, Body.GravityZCmPerSec2}, GroundN);
		const double LeanSpeedRatio = ClampValue(InOutState.LeanPumpBlend, 0.0, 1.0);
		const double EffectiveSlopeBoost = Config.DownhillSlopeBoost +
		                                   Config.BladeSlopeBoostBonus * InOutState.BladeEdgeBlend +
		                                   Config.LeanSlopeBoostBonus * LeanSpeedRatio;
		if (Dot(GravityTan, VelTan) >= -50.0 || Dot(GravityTan, ActiveTravelNose) > 0.0)
		{
			Out.LinearAccelCmPerSec2 = Add(Out.LinearAccelCmPerSec2, Scale(GravityTan, EffectiveSlopeBoost - 1.0));
		}

		// Low longitudinal glide friction (reduced 85% while balanced up on the blade)
		const bool bGlideAlongVel = bMovingInFlow || (InOutState.bRevertActive && SpeedTan > 120.0);
		const DVec3 VelDir = bGlideAlongVel ? SafeNormalize(VelTan, ActiveTravelNose) : ActiveTravelNose;
		const double NormalSupport = std::max(0.0, -Body.GravityZCmPerSec2 * Dot(GroundN, WorldUp));
		const double EffectiveGlideCoeff = Config.GlideFrictionCoeff * (1.0 - 0.85 * InOutState.BladeEdgeBlend);
		if (bGlideAlongVel)
		{
			const double GlideDecel = std::min(SpeedTan / 0.1, EffectiveGlideCoeff * NormalSupport);
			Out.LinearAccelCmPerSec2 = Add(Out.LinearAccelCmPerSec2, Scale(VelDir, -GlideDecel));
		}
		else if (std::fabs(VTravel) > 1e-3)
		{
			const double GlideDecel = std::min(std::fabs(VTravel) / 0.1, EffectiveGlideCoeff * NormalSupport);
			Out.LinearAccelCmPerSec2 =
			    Add(Out.LinearAccelCmPerSec2, Scale(ActiveTravelNose, (VTravel > 0.0 ? -1.0 : 1.0) * GlideDecel));
		}

		// 3-tier quadratic aerodynamic drag (holding W or Shift tucks cleanly)
		const bool bTuckActive =
		    ((Input.Throttle > 0.1) || (Input.bLeanForwardHeld && Input.Brake <= 0.05)) && (VTravel > 50.0);
		const double BaseDragScale = bTuckActive ? Config.TuckDragScale : 1.0;
		const double EffectiveDragScale =
		    BaseDragScale +
		    (std::min(BaseDragScale, Config.BladeDragScale) - BaseDragScale) * InOutState.BladeEdgeBlend;
		const DVec3 AeroDrag = Scale(VelTan, -Config.AeroDragCoeff * EffectiveDragScale * SpeedTan);
		Out.LinearAccelCmPerSec2 = Add(Out.LinearAccelCmPerSec2, AeroDrag);

		// Flat-ground skate / pump push (W or Shift pump) — decisive acceleration in both regular & switch stance
		const double EffectivePushInput =
		    std::max(Input.Throttle, (Input.bLeanForwardHeld && Input.Brake <= 0.05) ? (0.85 * LeanSpeedRatio) : 0.0);
		if (EffectivePushInput > 0.05 && VTravel < Config.FlatPushMaxSpeedCmPerSec)
		{
			const double PushRatio =
			    ClampValue(1.0 - std::max(0.0, VTravel) / Config.FlatPushMaxSpeedCmPerSec, 0.0, 1.0);
			const double ReversingRecoveryBoost = (VTravel < -20.0) ? 1.8 : 1.0;
			Out.LinearAccelCmPerSec2 = Add(Out.LinearAccelCmPerSec2,
			                               Scale(ActiveTravelNose, EffectivePushInput * Config.FlatPushAccelCmPerSec2 *
			                                                           ReversingRecoveryBoost * PushRatio));
		}

		// Snowplow / Power-Slash edge brake (S), with brief hold hysteresis before engaging reverse
		if (Input.Brake > 0.05)
		{
			if (VTravel > 80.0)
			{
				InOutState.ReverseHoldTimerSec = 0.0;
				const DVec3 BrakeDir = bGlideAlongVel ? VelDir : ActiveTravelNose;
				const double BrakeScale = bPowerSlash ? 0.72 : 1.0;
				Out.LinearAccelCmPerSec2 =
				    Add(Out.LinearAccelCmPerSec2,
				        Scale(BrakeDir, -Input.Brake * Config.EdgeBrakeDecelCmPerSec2 * BrakeScale));
			}
			else
			{
				InOutState.ReverseHoldTimerSec += Dt;
				if ((InOutState.ReverseHoldTimerSec >= 0.14 || VTravel < -15.0) &&
				    VTravel > -Config.ReverseMaxSpeedCmPerSec)
				{
					const double RevRatio =
					    ClampValue(1.0 - std::max(0.0, -VTravel) / Config.ReverseMaxSpeedCmPerSec, 0.0, 1.0);
					Out.LinearAccelCmPerSec2 =
					    Add(Out.LinearAccelCmPerSec2,
					        Scale(ActiveTravelNose, -Input.Brake * Config.ReverseAccelCmPerSec2 * RevRatio));
				}
				else if (VTravel > 0.0)
				{
					const double StopDecel = std::min(VTravel / Dt, Config.EdgeBrakeDecelCmPerSec2);
					Out.LinearAccelCmPerSec2 = Add(Out.LinearAccelCmPerSec2, Scale(ActiveTravelNose, -StopDecel));
				}
			}
		}
		else
		{
			InOutState.ReverseHoldTimerSec = 0.0;
		}

		const double SlipAngleRad = std::atan2(std::fabs(VLat), std::max(std::fabs(VFwd), 120.0));
		InOutState.SmoothedSlipAngleDeg =
		    DampScalar(InOutState.SmoothedSlipAngleDeg, SlipAngleRad * kRadToDeg, Dt, 0.05);

		// SSX / Steep velocity-arc snowboard carving & spinout-proof heading tracking (regular + switch + revert)
		const double CurrentYawRate = Dot(Body.AngularVelocityRadPerSec, GroundN);
		const double EffYawDamp = SafeDampingGain(Config.YawVelocityDamping, Dt);
		double YawAccelMag = 0.0;

		if (InOutState.bRevertActive)
		{
			InOutState.RevertTimerSec = std::max(0.0, InOutState.RevertTimerSec - Dt);
			const double Progress = ClampValue(1.0 - InOutState.RevertTimerSec / 0.34, 0.0, 1.0);
			const double Smooth = Progress * Progress * (3.0 - 2.0 * Progress);
			const DVec3 TargetFwd = SafeNormalize(
			    RotateVecAroundAxis(InOutState.RevertStartForward, GroundN, InOutState.RevertDirection * kPi * Smooth),
			    FwdTan);
			const double RevertYawErr = std::atan2(Dot(Cross(FwdTan, TargetFwd), GroundN), Dot(FwdTan, TargetFwd));
			const double FeedFwdRate = InOutState.RevertDirection * (kPi / 0.34) * 6.0 * Progress * (1.0 - Progress);
			const double TargetYawRate = ClampValue(RevertYawErr * 16.0 + FeedFwdRate, -12.0, 12.0);
			const double EffRevertDamp = SafeDampingGain(std::max(14.0, Config.YawVelocityDamping * 1.6), Dt);
			YawAccelMag = (TargetYawRate - CurrentYawRate) * EffRevertDamp;

			if (SpeedTan > 150.0)
			{
				Out.LinearAccelCmPerSec2 = Add(Out.LinearAccelCmPerSec2, Scale(VelDir, -0.18 * SpeedTan));
			}
			InOutState.VisualBankAngleDeg = InOutState.RevertDirection * 24.0 * std::sin(Progress * kPi);
			Out.VisualBankAngleDeg = InOutState.VisualBankAngleDeg;

			if (InOutState.RevertTimerSec <= 0.0)
			{
				InOutState.bRevertActive = false;
			}
		}
		else if (bMovingInFlow)
		{
			const DVec3 CarvePerp = SafeNormalize(Cross(GroundN, VelDir), RightTan);
			const double SpeedBlend = ClampValue((SpeedTan - 600.0) / 5000.0, 0.0, 1.0);
			const double BladeTurnScale = 1.0 + (Config.BladeCarveTurnBonus - 1.0) * InOutState.BladeEdgeBlend;
			const double EffectiveCarveRate =
			    Config.CarveYawRateRadPerSec * (1.0 - 0.52 * SpeedBlend) * (bPowerSlash ? 1.35 : 1.0) * BladeTurnScale;

			const double MaxCentripetal = std::max(Config.CarveLateralGripPeakCmPerSec2, SpeedTan * 2.5);
			const double CentripetalAccel =
			    ClampValue(SpeedTan * InOutState.EdgeAngle * EffectiveCarveRate, -MaxCentripetal, MaxCentripetal);
			Out.LinearAccelCmPerSec2 = Add(Out.LinearAccelCmPerSec2, Scale(CarvePerp, CentripetalAccel));

			// Carve scrub (greatly reduced when cleanly balanced on the blade edge)
			const double ScrubAccel = 0.08 * InOutState.EdgeAngle * InOutState.EdgeAngle * SpeedTan *
			                          (1.0 - 0.85 * InOutState.BladeEdgeBlend);
			Out.LinearAccelCmPerSec2 = Add(Out.LinearAccelCmPerSec2, Scale(VelDir, -ScrubAccel));

			// Traverse side-slope edge hold (counteracts cross-fall-line gravity drift)
			const double GravitySide = Dot(GravityTan, CarvePerp);
			const double SideHoldAccel = ClampValue(-0.80 * GravitySide, -Config.CarveLateralGripPeakCmPerSec2 * 0.5,
			                                        Config.CarveLateralGripPeakCmPerSec2 * 0.5);
			Out.LinearAccelCmPerSec2 = Add(Out.LinearAccelCmPerSec2, Scale(CarvePerp, SideHoldAccel));

			// Compute stylish snowboard nose-lead / power-slash slip target (aligned to ActiveTravelNose in regular or switch)
			double TargetSlipRad = InOutState.EdgeAngle * (16.0 * kDegToRad);
			if (bPowerSlash)
			{
				TargetSlipRad = InOutState.EdgeAngle * (44.0 * kDegToRad);
			}
			else if (Input.Brake > 0.1)
			{
				const double NoseSide = Dot(ActiveTravelNose, CarvePerp);
				const double BrakeSign = (std::fabs(InOutState.EdgeAngle) > 0.02)
				                             ? ((InOutState.EdgeAngle >= 0.0) ? 1.0 : -1.0)
				                             : ((NoseSide >= 0.0) ? 1.0 : -1.0);
				TargetSlipRad = BrakeSign * (24.0 * kDegToRad);
			}

			const DVec3 DesiredTravel = SafeNormalize(
			    Add(Scale(VelDir, std::cos(TargetSlipRad)), Scale(CarvePerp, std::sin(TargetSlipRad))), VelDir);
			const double YawErr =
			    std::atan2(Dot(Cross(ActiveTravelNose, DesiredTravel), GroundN), Dot(ActiveTravelNose, DesiredTravel));
			const double TargetYawRate =
			    ClampValue(YawErr * 9.0 + InOutState.EdgeAngle * EffectiveCarveRate, -4.8, 4.8);
			YawAccelMag = (TargetYawRate - CurrentYawRate) * EffYawDamp;
		}
		else
		{
			// Low-speed / stopped / reverse lateral plant + clean pivot steering
			const double LatPlantMag =
			    ClampValue(VLat * SafeDampingGain(8.0, Dt), -Config.CarveLateralGripPeakCmPerSec2 * 0.5,
			               Config.CarveLateralGripPeakCmPerSec2 * 0.5);
			Out.LinearAccelCmPerSec2 = Add(Out.LinearAccelCmPerSec2, Scale(RightTan, -LatPlantMag));

			const double SteerSignDir = (VTravel < -40.0) ? -0.7 : 1.0;
			const double TargetYawRate = InOutState.EdgeAngle * Config.CarveYawRateRadPerSec * SteerSignDir;
			YawAccelMag = (TargetYawRate - CurrentYawRate) * EffYawDamp;
		}
		Out.AngularAccelRadPerSec2 = Add(Out.AngularAccelRadPerSec2, Scale(GroundN, YawAccelMag));

		// Grounded PD attitude alignment (leans deeper into blade carves; tracks rapidly on vert transitions)
		const double LeanFactor = 0.26 + 0.16 * InOutState.BladeEdgeBlend;
		const DVec3 TargetUp = SafeNormalize(Add(GroundN, Scale(RightTan, InOutState.EdgeAngle * LeanFactor)), GroundN);
		const DQuat QAlign = ShortestArcQuat(BoardUp, TargetUp);
		DVec3 AlignAxis;
		double AlignAngle;
		QuatToAxisAngle(QAlign, AlignAxis, AlignAngle);
		const DVec3 TiltAngVel = ProjectOnPlane(Body.AngularVelocityRadPerSec, GroundN);
		const double VertAttStiffScale = InOutState.bOnVertRamp ? 2.6 : 1.0;
		const double VertAttDampScale = InOutState.bOnVertRamp ? 1.6 : 1.0;
		const double EffAttDamp = SafeDampingGain(Config.GroundAttitudeDamping * VertAttDampScale, Dt);
		const DVec3 AttitudeAccel =
		    Sub(Scale(AlignAxis, AlignAngle * Config.GroundAttitudeStiffness * VertAttStiffScale),
		        Scale(TiltAngVel, EffAttDamp));
		Out.AngularAccelRadPerSec2 = Add(Out.AngularAccelRadPerSec2, AttitudeAccel);

		// Hard speed cap
		const double TotalSpeed = Length(Body.LinearVelocityCmPerSec);
		if (TotalSpeed > Config.MaxSpeedCmPerSec)
		{
			const DVec3 VelNorm = SafeNormalize(Body.LinearVelocityCmPerSec);
			Out.LinearAccelCmPerSec2 =
			    Add(Out.LinearAccelCmPerSec2, Scale(VelNorm, -(TotalSpeed - Config.MaxSpeedCmPerSec) * 20.0));
		}
		return Out;
	}

	// --- Branch B: Airborne & Trick Controls ---
	InOutState.ActiveGrindTrickId = 0;
	ResetVertCurveTracking(InOutState);
	if (InOutState.bInVertAir)
	{
		InOutState.VertAirTimerSec += Dt;
		if (InOutState.VertAirTimerSec > 10.0 || InOutState.bIsWipedOut)
		{
			InOutState.bInVertAir = false;
			InOutState.VertAirTimerSec = 0.0;
		}
		else if (Input.bLeanForwardHeld)
		{
			// Mid-air Shift unlock lets player air cleanly onto upper deck or spine-transfer between opposite pipes.
			const DVec3 BowlInward = SafeNormalize(InOutState.VertWallNormal, {1.0, 0.0, 0.0});
			Out.LinearVelocityImpulseCmPerSec = Add(Out.LinearVelocityImpulseCmPerSec, Scale(BowlInward, -220.0));
			InOutState.bInVertAir = false;
			InOutState.VertAirTimerSec = 0.0;
		}
	}
	if (InOutState.bIsWipedOut)
	{
		InOutState.WipeoutTimerSec = std::max(0.0, InOutState.WipeoutTimerSec - Dt);
		if (InOutState.WipeoutTimerSec <= 0.0)
		{
			InOutState.bIsWipedOut = false;
		}
	}

	// C (GrabModifier) + Mouse Grabs with commitment window + release swap cooldown so spamming cannot fire instant tricks.
	const bool bPrevGrabActive = (InOutState.CommittedGrabTrickId != 0 || InOutState.ActiveGrabTrickId != 0);
	InOutState.GrabCommitTimerSec = std::max(0.0, InOutState.GrabCommitTimerSec - Dt);
	if (!InOutState.bIsWipedOut && Input.bGrabHeld && Input.RequestedGrabTrickId != 0)
	{
		if (InOutState.CommittedGrabTrickId == 0)
		{
			if (InOutState.GrabSwapCooldownSec <= 0.0)
			{
				InOutState.CommittedGrabTrickId = Input.RequestedGrabTrickId;
				InOutState.GrabCommitTimerSec = Config.TrickMinCommitSec;
			}
		}
		else if (Input.RequestedGrabTrickId != InOutState.CommittedGrabTrickId && InOutState.GrabCommitTimerSec <= 0.0)
		{
			InOutState.CommittedGrabTrickId = Input.RequestedGrabTrickId;
			InOutState.GrabCommitTimerSec = Config.TrickMinCommitSec;
		}
		InOutState.ActiveGrabTrickId = InOutState.CommittedGrabTrickId;
	}
	else
	{
		if (bPrevGrabActive && !InOutState.bIsWipedOut)
		{
			InOutState.GrabSwapCooldownSec = Config.TrickSwapCooldownSec;
		}
		InOutState.CommittedGrabTrickId = 0;
		InOutState.GrabCommitTimerSec = 0.0;
		InOutState.ActiveGrabTrickId = 0;
	}

	// LMB + Mouse Cart Flip Tricks (Kickflip, Heelflip, Pop Shuv-It, 360 Flip) + Catch Mechanic
	InOutState.CartFlipCommitTimerSec = std::max(0.0, InOutState.CartFlipCommitTimerSec - Dt);
	const bool bPrevFlipHeld = InOutState.bCartFlipWasHeld;
	InOutState.bCartFlipWasHeld = Input.bFlipTrickHeld;

	if (!InOutState.bIsWipedOut)
	{
		if (Input.bFlipTrickHeld)
		{
			if (InOutState.ActiveCartFlipId == 0)
			{
				uint8_t CandidateId = Input.RequestedCartFlipId;
				FCartFlipSpinSpec Spec = ResolveCartFlipSpec(CandidateId, CartFlipSpecs, NumCartFlipSpecs);
				const bool bResumingUncaught =
				    InOutState.bCartFlipUncaughtRisk && (InOutState.LastUncaughtCartFlipId != 0);
				if (!IsSpinSpecActive(Spec) && bResumingUncaught)
				{
					CandidateId = InOutState.LastUncaughtCartFlipId;
					Spec = ResolveCartFlipSpec(CandidateId, CartFlipSpecs, NumCartFlipSpecs);
				}
				if (IsSpinSpecActive(Spec) && (bResumingUncaught || InOutState.CartFlipSwapCooldownSec <= 0.0))
				{
					InOutState.ActiveCartFlipId = CandidateId;
					InOutState.LastUncaughtCartFlipId = CandidateId;
					InOutState.CartFlipCommitTimerSec = Config.TrickMinCommitSec;
					if (!InOutState.bCartFlipUncaughtRisk)
					{
						InOutState.CartFlipAnglesDeg = {};
						InOutState.CartFlipRotations = 0.0;
					}
					InOutState.bCartFlipUncaughtRisk = true;
				}
			}
			if (InOutState.ActiveCartFlipId != 0)
			{
				const FCartFlipSpinSpec Spec =
				    ResolveCartFlipSpec(InOutState.ActiveCartFlipId, CartFlipSpecs, NumCartFlipSpecs);
				AdvanceCartFlipSpin(InOutState, Spec, Dt);
				InOutState.bCartFlipUncaughtRisk = true;
			}
		}
		else if (InOutState.ActiveCartFlipId != 0)
		{
			const FCartFlipSpinSpec Spec =
			    ResolveCartFlipSpec(InOutState.ActiveCartFlipId, CartFlipSpecs, NumCartFlipSpecs);
			if (!Config.bEnableFlipCatchMechanic)
			{
				// Easy mode: auto-finish current flip turn until upright-aligned before catching cleanly.
				const double AxisErrDeg =
				    MaxActiveAxisAngleErrorDeg(InOutState.CartFlipAnglesDeg, Spec.SpinRateDegPerSec);
				const double MaxRate =
				    std::max({std::fabs(Spec.SpinRateDegPerSec.X), std::fabs(Spec.SpinRateDegPerSec.Y),
				              std::fabs(Spec.SpinRateDegPerSec.Z)});
				const double EasyTolDeg = std::max(25.0, MaxRate * Dt * 0.65);
				if (InOutState.CartFlipRotations < 0.85 || InOutState.CartFlipCommitTimerSec > 0.0 ||
				    AxisErrDeg > EasyTolDeg)
				{
					AdvanceCartFlipSpin(InOutState, Spec, Dt);
				}
				else
				{
					EmitCartFlipCaught(InOutState, Out, false, 0.14, Config.TrickSwapCooldownSec);
				}
			}
			else if (bPrevFlipHeld)
			{
				// Release moment with manual Catch enabled: check if flipped >= ~0.65 rot and aligned within tolerance.
				const double AxisErrDeg =
				    MaxActiveAxisAngleErrorDeg(InOutState.CartFlipAnglesDeg, Spec.SpinRateDegPerSec);
				if (InOutState.CartFlipRotations >= 0.65 && AxisErrDeg <= Config.FlipCatchToleranceDeg)
				{
					EmitCartFlipCaught(InOutState, Out, true, 0.16, Config.TrickSwapCooldownSec);
				}
				else
				{
					// Missed timing: save LastUncaughtCartFlipId so holding LMB again resumes spinning to catch it.
					InOutState.LastUncaughtCartFlipId = InOutState.ActiveCartFlipId;
					InOutState.ActiveCartFlipId = 0;
				}
			}
		}
	}
	else
	{
		InOutState.ActiveCartFlipId = 0;
		InOutState.LastUncaughtCartFlipId = 0;
		InOutState.bCartFlipUncaughtRisk = false;
		InOutState.CartFlipAnglesDeg = {};
	}
	InOutState.bBladeCarveActive = false;
	InOutState.BladeSustainTimerSec = 0.0;
	InOutState.BladeEdgeBlend = DampScalar(InOutState.BladeEdgeBlend, 0.0, Dt, 0.18);
	InOutState.EdgeAngle = MoveToward(InOutState.EdgeAngle, 0.0, Config.EdgeFallRate * Dt);
	InOutState.VisualBankAngleDeg = InOutState.EdgeAngle * Config.VisualCarveBankMaxDeg;
	Out.VisualBankAngleDeg = InOutState.VisualBankAngleDeg;
	InOutState.AirTimeSec += Dt;

	// Light airborne aero drag so huge launches stay below MaxSpeedCmPerSec
	const double AirSpeed = Length(Body.LinearVelocityCmPerSec);
	if (AirSpeed > 1.0)
	{
		Out.LinearAccelCmPerSec2 = Scale(Body.LinearVelocityCmPerSec, -Config.AeroDragCoeff * 0.45 * AirSpeed);
		if (AirSpeed > Config.MaxSpeedCmPerSec)
		{
			const DVec3 VelNorm = SafeNormalize(Body.LinearVelocityCmPerSec);
			Out.LinearAccelCmPerSec2 =
			    Add(Out.LinearAccelCmPerSec2, Scale(VelNorm, -(AirSpeed - Config.MaxSpeedCmPerSec) * 18.0));
		}
	}

	// THPS Vertical-Plane Quarter-Pipe Air Lock: critically damped normal control keeps the sled
	// locked perpendicular to the lip vertical plane while leaving natural Z gravity and lateral drift free.
	if (InOutState.bInVertAir && bVertGateEnabled && !Input.bLeanForwardHeld && !InOutState.bIsWipedOut)
	{
		const DVec3 BowlInward = SafeNormalize(InOutState.VertWallNormal, {1.0, 0.0, 0.0});
		const DVec3 WallSide = SafeNormalize(Cross(WorldUp, BowlInward), {0.0, 1.0, 0.0});
		const DVec3 HorizOffset = {Body.Position.X - InOutState.VertLipAnchorPos.X,
		                           Body.Position.Y - InOutState.VertLipAnchorPos.Y, 0.0};
		const double PlaneErr = Dot(HorizOffset, BowlInward);
		const double DesiredInwardVel = ClampValue(-PlaneErr * 12.0, -340.0, 340.0);
		const double CurInwardVel = Dot(Body.LinearVelocityCmPerSec, BowlInward);
		const double SnapGain = ClampValue(Config.VertRampSnapStrength, 0.5, 1.5);
		const double AccelInward =
		    ClampValue((DesiredInwardVel - CurInwardVel) * SafeDampingGain(20.0, Dt), -4800.0, 4800.0) * SnapGain;
		const double CurSideVel = Dot(Body.LinearVelocityCmPerSec, WallSide);
		const double AccelSide = -CurSideVel * SafeDampingGain(0.18, Dt);
		Out.LinearAccelCmPerSec2 =
		    Add(Out.LinearAccelCmPerSec2, Add(Scale(BowlInward, AccelInward), Scale(WallSide, AccelSide)));
	}

	// Shift Lean Forward airborne stomp-down over small humps (suppressed whenever Space Ollie fired until solid landing).
	if (Input.bLeanForwardHeld && !InOutState.bLeanPumpSuppressed && !InOutState.bIsWipedOut &&
	    !InOutState.bSelfRightingActive && InOutState.LeanPumpBlend > 0.01)
	{
		Out.LinearAccelCmPerSec2 = Add(Out.LinearAccelCmPerSec2,
		                               Scale(WorldUp, -Config.LeanAirStompAccelCmPerSec2 * InOutState.LeanPumpBlend));
		if (Body.LinearVelocityCmPerSec.Z > 0.0)
		{
			Out.LinearAccelCmPerSec2 =
			    Add(Out.LinearAccelCmPerSec2, Scale(WorldUp, -Body.LinearVelocityCmPerSec.Z *
			                                                     SafeDampingGain(3.2 * InOutState.LeanPumpBlend, Dt)));
		}
	}

	const DVec3 WLocal = QuatUnrotateVec(Body.Rotation, Body.AngularVelocityRadPerSec);
	const double EffectiveYawRateDeg = WLocal.Z * kRadToDeg;

	// Track airborne trick rotation accumulators
	InOutState.Trick.AirTimeSeconds += Dt;
	InOutState.Trick.AccumulatedPitchDeg += (WLocal.Y * kRadToDeg) * Dt;
	InOutState.Trick.AccumulatedRollDeg += (-WLocal.X * kRadToDeg) * Dt;
	InOutState.Trick.AccumulatedYawDeg += EffectiveYawRateDeg * Dt;

	const int32_t NewFrontflips = (InOutState.Trick.AccumulatedPitchDeg > 0.0)
	                                  ? CountFullRotations(InOutState.Trick.AccumulatedPitchDeg, 45.0)
	                                  : 0;
	const int32_t NewBackflips = (InOutState.Trick.AccumulatedPitchDeg < 0.0)
	                                 ? CountFullRotations(InOutState.Trick.AccumulatedPitchDeg, 45.0)
	                                 : 0;
	const int32_t NewBarrelRolls = CountFullRotations(InOutState.Trick.AccumulatedRollDeg, 45.0);
	const int32_t NewSpinHalves = CountHalfTurns(InOutState.Trick.AccumulatedYawDeg, 45.0);

	const bool bMilestoneHit =
	    (NewFrontflips > InOutState.Trick.Frontflips) || (NewBackflips > InOutState.Trick.Backflips) ||
	    (NewBarrelRolls > InOutState.Trick.BarrelRolls) || (NewSpinHalves > InOutState.Trick.SpinHalfTurns);

	InOutState.Trick.Frontflips = std::max(InOutState.Trick.Frontflips, NewFrontflips);
	InOutState.Trick.Backflips = std::max(InOutState.Trick.Backflips, NewBackflips);
	InOutState.Trick.BarrelRolls = std::max(InOutState.Trick.BarrelRolls, NewBarrelRolls);
	InOutState.Trick.SpinHalfTurns = std::max(InOutState.Trick.SpinHalfTurns, NewSpinHalves);

	if (bMilestoneHit)
	{
		Out.Events.push_back(
		    MakeTrickEvent(ETrickEventType::FlipMilestone, InOutState.Trick, InOutState.bRidingSwitch));
	}

	const bool bInOlliePitchGrace =
	    bOllieLaunchedThisStep || (InOutState.AirTimeSec < 0.06 && InOutState.OllieCooldownSec > 0.0);

	if (InOutState.bSelfRightingActive || InOutState.bIsWipedOut)
	{
		const DQuat QRecover = ShortestArcQuat(BoardUp, WorldUp);
		DVec3 RAxis;
		double RAng;
		QuatToAxisAngle(QRecover, RAxis, RAng);
		Out.AngularAccelRadPerSec2 = Sub(Scale(RAxis, RAng * Config.SelfRightTorqueAccel),
		                                 Scale(Body.AngularVelocityRadPerSec, SafeDampingGain(4.0, Dt)));
	}
	else if ((Input.bSpaceHeld || Input.bBarrelRollHeld) && !bInOlliePitchGrace)
	{
		const double PitchCmd = Input.bSpaceHeld ? ClampValue(Input.Throttle - Input.Brake, -1.0, 1.0) : 0.0;
		const double RollCmd = Input.bBarrelRollHeld ? 1.0 : 0.0;
		const double YawCmd = Input.bSpaceHeld ? ClampValue(Input.YawInputQE, -1.0, 1.0) : 0.0;

		auto CalcAxisAccel = [&](double Cmd, double AccelMag, double CurW) -> double
		{
			if (std::fabs(Cmd) < 0.05)
			{
				return -CurW * SafeDampingGain(Config.AirReleaseDamping, Dt);
			}
			const double Windup = 0.80 + 0.20 * ClampValue(std::fabs(CurW) / 2.0, 0.0, 1.0);
			const double Desired = Cmd * AccelMag * Windup;
			if ((Desired > 0.0 && CurW >= Config.AirMaxAngSpeedRad) ||
			    (Desired < 0.0 && CurW <= -Config.AirMaxAngSpeedRad))
			{
				return -(CurW - ((Desired > 0.0) ? Config.AirMaxAngSpeedRad : -Config.AirMaxAngSpeedRad)) *
				       SafeDampingGain(8.0, Dt);
			}
			return Desired;
		};

		// Verified UE Z-Up axes:
		// -W_local.X = right barrel roll (held F)
		// +W_local.Y = nose down (+W frontflip), -W_local.Y = nose up (+S backflip)
		// +W_local.Z = yaw right (+D), -W_local.Z = yaw left (+A) around BoardUp (works naturally in vert and flat air)
		const DVec3 LocalAngAccel{CalcAxisAccel(-RollCmd, Config.AirRollAccelRad, WLocal.X),
		                          CalcAxisAccel(PitchCmd, Config.AirPitchAccelRad, WLocal.Y),
		                          CalcAxisAccel(YawCmd, Config.AirYawAccelRad, WLocal.Z)};

		Out.AngularAccelRadPerSec2 = QuatRotateVec(Body.Rotation, LocalAngAccel);
	}
	else if (InOutState.bInVertAir || (bInOlliePitchGrace && Input.bSpaceHeld))
	{
		// Never auto-upright during vert tricks or straight vert airs: hold launch attitude and damp spin cleanly.
		Out.AngularAccelRadPerSec2 =
		    Scale(Body.AngularVelocityRadPerSec, -SafeDampingGain(Config.AirReleaseDamping, Dt));
	}
	else
	{
		Out.AngularAccelRadPerSec2 =
		    ComputeAirAutoLevelAccel(BoardUp, WorldUp, Body.AngularVelocityRadPerSec, WorldUp,
		                             Config.AirAutoLevelStiffness, Config.AirAutoLevelDamping, Dt, 1.4);
	}

	return Out;
}
} // namespace

FSledForceOutput StepSledPhysics(const FSledBodyState& RawBody, const FSledInputState& RawInput,
                                 const FSledGroundProbe Probes[5], const FSledGrindSample& GrindSample,
                                 const FSledTuningConfig& RawConfig, double RawDt, FSledSimState& InOutState,
                                 const FCartFlipSpinSpec* CartFlipSpecs, int32_t NumCartFlipSpecs,
                                 const FSledVertProbe* VertProbe)
{
	FSledTuningConfig Config = RawConfig;
	Config.ClampAndSanitize();

	const double Dt = ClampValue(RawDt, 1e-5, 0.05);

	FSledBodyState Body = RawBody;
	if (!IsFiniteVec(Body.Position))
	{
		Body.Position = {};
	}
	if (!IsFiniteQuat(Body.Rotation))
	{
		Body.Rotation = {0.0, 0.0, 0.0, 1.0};
	}
	Body.Rotation = QuatNormalize(Body.Rotation);
	if (!IsFiniteVec(Body.LinearVelocityCmPerSec))
	{
		Body.LinearVelocityCmPerSec = {};
	}
	if (!IsFiniteVec(Body.AngularVelocityRadPerSec))
	{
		Body.AngularVelocityRadPerSec = {};
	}
	if (!std::isfinite(Body.GravityZCmPerSec2))
	{
		Body.GravityZCmPerSec2 = -980.0;
	}

	FSledInputState Input = RawInput;
	Input.Throttle = ClampValue(Input.Throttle, 0.0, 1.0);
	Input.Brake = ClampValue(Input.Brake, 0.0, 1.0);
	Input.Steer = ClampValue(Input.Steer, -1.0, 1.0);
	Input.YawInputQE = ClampValue(Input.YawInputQE, -1.0, 1.0);

	FSledGrindSample SafeGrind = GrindSample;
	if (!IsFiniteVec(SafeGrind.SplinePosition) || !IsFiniteVec(SafeGrind.SplineTangent) ||
	    !IsFiniteVec(SafeGrind.SplineUp) || !std::isfinite(SafeGrind.DistanceToSplineCm))
	{
		SafeGrind.bValid = false;
		SafeGrind.bStillOnSpline = false;
	}

	FSledForceOutput Out = StepSledPhysicsImpl(Body, Input, Probes, SafeGrind, Config, Dt, InOutState, CartFlipSpecs,
	                                           NumCartFlipSpecs, VertProbe);
	RecordExpectedNextMaxSpeed(Body, Out, Dt, InOutState);
	return Out;
}

} // namespace CupSled::Core
