// Contract:
// Owns: Pure ISO C++20 horizon-locked chase camera solver with velocity tracking, Spacebar air-trick lock, mouse free-look recentering, and speed FOV.
// Inputs: FSledCameraInput, FSledTuningConfig, dt, and persistent FSledCameraState.
// Outputs: FSledCameraOutput (pivot position, absolute yaw/pitch/roll=0, dynamic FOV, arm length).
// Invariants: ArmRollDeg is always 0.0; smooth analytical exponential damping is frame-rate independent; Space trick-lock freezes chase angles during flips.
// Dependencies: Core/SledTypes.h, Core/SledMath.h.

#pragma once

#include "Core/SledTypes.h"

namespace CupSled::Core
{

FSledCameraOutput StepSledCamera(const FSledCameraInput& Input, const FSledTuningConfig& Config, double Dt,
                                 FSledCameraState& InOutState);

} // namespace CupSled::Core
