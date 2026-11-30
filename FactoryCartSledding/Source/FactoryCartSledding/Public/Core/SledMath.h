// Contract:
// Owns: Pure ISO C++20 UE Z-Up vector, quaternion, angle wrapping, and frame-rate-independent damping math.
// Inputs: DVec3, DQuat, scalar angles, dt, and exponential time constants tau.
// Outputs: Orthonormal basis vectors, normalized quaternions, wrapped angles, and analytical smoothing alphas.
// Invariants: All helpers guard zero-length vectors, NaNs, and acos domain bounds; ExpDecayAlpha(dt1+dt2) == composed ExpDecayAlpha(dt1), ExpDecayAlpha(dt2).
// Dependencies: Core/SledTypes.h and C++20 stdlib (<cmath>).

#pragma once

#include "Core/SledTypes.h"

namespace CupSled::Core
{

inline constexpr double kPi = 3.14159265358979323846;
inline constexpr double kDegToRad = kPi / 180.0;
inline constexpr double kRadToDeg = 180.0 / kPi;

double ClampValue(double Value, double Lo, double Hi);
bool IsFiniteVec(const DVec3& V);
bool IsFiniteQuat(const DQuat& Q);

DVec3 Add(const DVec3& A, const DVec3& B);
DVec3 Sub(const DVec3& A, const DVec3& B);
DVec3 Scale(const DVec3& V, double S);
double Dot(const DVec3& A, const DVec3& B);
DVec3 Cross(const DVec3& A, const DVec3& B);
double LengthSq(const DVec3& V);
double Length(const DVec3& V);
DVec3 SafeNormalize(const DVec3& V, const DVec3& Fallback = {1.0, 0.0, 0.0});
DVec3 ProjectOnPlane(const DVec3& V, const DVec3& PlaneNormal);

DQuat QuatNormalize(const DQuat& Q);
DQuat QuatMultiply(const DQuat& A, const DQuat& B);
DQuat QuatConjugate(const DQuat& Q);
DVec3 QuatRotateVec(const DQuat& Q, const DVec3& V);
DVec3 QuatUnrotateVec(const DQuat& Q, const DVec3& V);
DQuat QuatFromAxisAngle(const DVec3& Axis, double AngleRad);
DQuat QuatFromEulerDeg(double PitchDeg, double YawDeg, double RollDeg);
void QuatToBasis(const DQuat& Q, DVec3& OutFwd, DVec3& OutRight, DVec3& OutUp);
DQuat ShortestArcQuat(const DVec3& FromDir, const DVec3& ToDir);

double WrapAngleDeg180(double Deg);
double ExpDecayAlpha(double Dt, double TauSec);
double DampScalar(double Current, double Target, double Dt, double TauSec);
double DampAngleDeg(double CurrentDeg, double TargetDeg, double Dt, double TauSec);
DVec3 DampVec3(const DVec3& Current, const DVec3& Target, double Dt, double TauSec);

} // namespace CupSled::Core
