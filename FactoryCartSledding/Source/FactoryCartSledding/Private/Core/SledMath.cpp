#include "Core/SledMath.h"

#include <algorithm>
#include <cmath>

namespace CupSled::Core
{

double ClampValue(double Value, double Lo, double Hi)
{
	if (!std::isfinite(Value))
	{
		return Lo;
	}
	return std::clamp(Value, Lo, Hi);
}

bool IsFiniteVec(const DVec3& V)
{
	return std::isfinite(V.X) && std::isfinite(V.Y) && std::isfinite(V.Z);
}

bool IsFiniteQuat(const DQuat& Q)
{
	return std::isfinite(Q.X) && std::isfinite(Q.Y) && std::isfinite(Q.Z) && std::isfinite(Q.W);
}

DVec3 Add(const DVec3& A, const DVec3& B)
{
	return {A.X + B.X, A.Y + B.Y, A.Z + B.Z};
}

DVec3 Sub(const DVec3& A, const DVec3& B)
{
	return {A.X - B.X, A.Y - B.Y, A.Z - B.Z};
}

DVec3 Scale(const DVec3& V, double S)
{
	return {V.X * S, V.Y * S, V.Z * S};
}

double Dot(const DVec3& A, const DVec3& B)
{
	return A.X * B.X + A.Y * B.Y + A.Z * B.Z;
}

DVec3 Cross(const DVec3& A, const DVec3& B)
{
	return {A.Y * B.Z - A.Z * B.Y, A.Z * B.X - A.X * B.Z, A.X * B.Y - A.Y * B.X};
}

double LengthSq(const DVec3& V)
{
	return Dot(V, V);
}

double Length(const DVec3& V)
{
	return std::sqrt(LengthSq(V));
}

DVec3 SafeNormalize(const DVec3& V, const DVec3& Fallback)
{
	if (!IsFiniteVec(V))
	{
		return Fallback;
	}
	const double LenSq = LengthSq(V);
	if (LenSq <= 1e-16)
	{
		return Fallback;
	}
	const double InvLen = 1.0 / std::sqrt(LenSq);
	return {V.X * InvLen, V.Y * InvLen, V.Z * InvLen};
}

DVec3 ProjectOnPlane(const DVec3& V, const DVec3& PlaneNormal)
{
	const DVec3 N = SafeNormalize(PlaneNormal, {0.0, 0.0, 1.0});
	return Sub(V, Scale(N, Dot(V, N)));
}

DQuat QuatNormalize(const DQuat& Q)
{
	if (!IsFiniteQuat(Q))
	{
		return {0.0, 0.0, 0.0, 1.0};
	}
	const double LenSq = Q.X * Q.X + Q.Y * Q.Y + Q.Z * Q.Z + Q.W * Q.W;
	if (LenSq <= 1e-16)
	{
		return {0.0, 0.0, 0.0, 1.0};
	}
	const double InvLen = 1.0 / std::sqrt(LenSq);
	return {Q.X * InvLen, Q.Y * InvLen, Q.Z * InvLen, Q.W * InvLen};
}

DQuat QuatMultiply(const DQuat& A, const DQuat& B)
{
	return QuatNormalize({A.W * B.X + A.X * B.W + A.Y * B.Z - A.Z * B.Y, A.W * B.Y - A.X * B.Z + A.Y * B.W + A.Z * B.X,
	                      A.W * B.Z + A.X * B.Y - A.Y * B.X + A.Z * B.W,
	                      A.W * B.W - A.X * B.X - A.Y * B.Y - A.Z * B.Z});
}

DQuat QuatConjugate(const DQuat& Q)
{
	return {-Q.X, -Q.Y, -Q.Z, Q.W};
}

DVec3 QuatRotateVec(const DQuat& Q, const DVec3& V)
{
	const DQuat NQ = QuatNormalize(Q);
	const DVec3 QVec{NQ.X, NQ.Y, NQ.Z};
	const DVec3 T = Scale(Cross(QVec, V), 2.0);
	return Add(V, Add(Scale(T, NQ.W), Cross(QVec, T)));
}

DVec3 QuatUnrotateVec(const DQuat& Q, const DVec3& V)
{
	return QuatRotateVec(QuatConjugate(QuatNormalize(Q)), V);
}

DQuat QuatFromAxisAngle(const DVec3& Axis, double AngleRad)
{
	if (!std::isfinite(AngleRad))
	{
		return {0.0, 0.0, 0.0, 1.0};
	}
	const DVec3 N = SafeNormalize(Axis, {0.0, 0.0, 1.0});
	const double Half = 0.5 * AngleRad;
	const double S = std::sin(Half);
	const double C = std::cos(Half);
	return QuatNormalize({N.X * S, N.Y * S, N.Z * S, C});
}

DQuat QuatFromEulerDeg(double PitchDeg, double YawDeg, double RollDeg)
{
	// Match UE FRotator::Quaternion() left-handed Z-Up convention:
	// +Yaw = right around +Z, +Pitch = nose up around -Y, +Roll = right-wing down around +X (Wait: verify UE!)
	// In DemoCamMath / UE FRotator(Pitch, Yaw, Roll):
	// Yaw around +Z by +YawDeg: Forward(1,0,0) -> (cosY, sinY, 0).
	// Pitch around +Y by -PitchDeg (or right-hand rule: +Z x +X = +Y; rotating +X toward +Z is negative right-hand angle around +Y).
	// Roll around +X by -RollDeg or +RollDeg: let's compose exact UE basis axes directly so EulerToQuat is 100% consistent with QuatToBasis!
	const double PR = PitchDeg * kDegToRad;
	const double YR = YawDeg * kDegToRad;
	const double RR = RollDeg * kDegToRad;

	const double SP = std::sin(PR * 0.5);
	const double CP = std::cos(PR * 0.5);
	const double SY = std::sin(YR * 0.5);
	const double CY = std::cos(YR * 0.5);
	const double SR = std::sin(RR * 0.5);
	const double CR = std::cos(RR * 0.5);

	// Exact Unreal Engine FRotator::Quaternion() formula:
	DQuat Out{};
	Out.X = CR * SP * SY - SR * CP * CY;
	Out.Y = -CR * SP * CY - SR * CP * SY;
	Out.Z = CR * CP * SY - SR * SP * CY;
	Out.W = CR * CP * CY + SR * SP * SY;
	return QuatNormalize(Out);
}

void QuatToBasis(const DQuat& Q, DVec3& OutFwd, DVec3& OutRight, DVec3& OutUp)
{
	const DQuat NQ = QuatNormalize(Q);
	OutFwd = SafeNormalize(QuatRotateVec(NQ, {1.0, 0.0, 0.0}), {1.0, 0.0, 0.0});
	OutRight = SafeNormalize(QuatRotateVec(NQ, {0.0, 1.0, 0.0}), {0.0, 1.0, 0.0});
	OutUp = SafeNormalize(QuatRotateVec(NQ, {0.0, 0.0, 1.0}), {0.0, 0.0, 1.0});
}

DQuat ShortestArcQuat(const DVec3& FromDir, const DVec3& ToDir)
{
	const DVec3 A = SafeNormalize(FromDir, {0.0, 0.0, 1.0});
	const DVec3 B = SafeNormalize(ToDir, {0.0, 0.0, 1.0});
	const double D = ClampValue(Dot(A, B), -1.0, 1.0);
	if (D > 0.999999)
	{
		return {0.0, 0.0, 0.0, 1.0};
	}
	if (D < -0.999999)
	{
		DVec3 Ortho = Cross({1.0, 0.0, 0.0}, A);
		if (LengthSq(Ortho) < 1e-6)
		{
			Ortho = Cross({0.0, 1.0, 0.0}, A);
		}
		return QuatFromAxisAngle(Ortho, kPi);
	}
	const DVec3 Axis = Cross(A, B);
	const double S = std::sqrt((1.0 + D) * 2.0);
	const double InvS = 1.0 / S;
	return QuatNormalize({Axis.X * InvS, Axis.Y * InvS, Axis.Z * InvS, S * 0.5});
}

double WrapAngleDeg180(double Deg)
{
	if (!std::isfinite(Deg))
	{
		return 0.0;
	}
	double Wrapped = std::fmod(Deg + 180.0, 360.0);
	if (Wrapped < 0.0)
	{
		Wrapped += 360.0;
	}
	return Wrapped - 180.0;
}

double ExpDecayAlpha(double Dt, double TauSec)
{
	if (!std::isfinite(Dt) || Dt <= 0.0)
	{
		return 0.0;
	}
	if (!std::isfinite(TauSec) || TauSec <= 1e-6)
	{
		return 1.0;
	}
	return 1.0 - std::exp(-Dt / TauSec);
}

double DampScalar(double Current, double Target, double Dt, double TauSec)
{
	const double Alpha = ExpDecayAlpha(Dt, TauSec);
	return Current + (Target - Current) * Alpha;
}

double DampAngleDeg(double CurrentDeg, double TargetDeg, double Dt, double TauSec)
{
	const double Alpha = ExpDecayAlpha(Dt, TauSec);
	const double Delta = WrapAngleDeg180(TargetDeg - CurrentDeg);
	return WrapAngleDeg180(CurrentDeg + Delta * Alpha);
}

DVec3 DampVec3(const DVec3& Current, const DVec3& Target, double Dt, double TauSec)
{
	const double Alpha = ExpDecayAlpha(Dt, TauSec);
	return Add(Current, Scale(Sub(Target, Current), Alpha));
}

} // namespace CupSled::Core
