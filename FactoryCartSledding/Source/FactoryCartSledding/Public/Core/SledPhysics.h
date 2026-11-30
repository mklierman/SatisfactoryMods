// Contract:
// Owns: Pure ISO C++20 snowboard carving physics, 4-corner + nose-rocker suspension, Option A air flip controls, experimental rail grinding, and trick accumulator.
// Inputs: FSledBodyState, FSledInputState, 5 FSledGroundProbe results, optional FSledGrindSample, FSledTuningConfig, and fixed/substep dt.
// Outputs: FSledForceOutput (mass-normalized accelerations, impulses, optional grind velocity target, trick events) and updated FSledSimState.
// Invariants: Never produces NaN/Inf; zero energy gain from flat-ground carving; unoccupied carts stay parked; airborne coyote/debounce avoids seam flicker.
// Dependencies: Core/SledTypes.h, Core/SledMath.h.

#pragma once

#include "Core/SledTypes.h"

namespace CupSled::Core
{

void DefaultProbeLocalAnchors(DVec3 OutAnchors[5]);

bool IsSledUpsideDownOnGround(const DVec3& BoardUp, const DVec3& GroundN, bool bOnVertRamp, bool bInVertAir);

bool ClampExternalContactVelocitySpike(DVec3& InOutVelCmPerSec, const FSledSimState& State, bool bHasDriver,
                                       bool bSubmergedInWater);

bool IsValidTopGrindApproach(const DVec3& SledPos, const DVec3& SledVel, const DVec3& SurfaceTopPt,
                             const DVec3& RailTan, const DVec3& RailUp, double DistAlongCm, double RailLengthCm,
                             double CaptureRadiusCm);

FSledForceOutput StepSledPhysics(const FSledBodyState& Body, const FSledInputState& Input,
                                 const FSledGroundProbe Probes[5], const FSledGrindSample& GrindSample,
                                 const FSledTuningConfig& Config, double Dt, FSledSimState& InOutState,
                                 const FCartFlipSpinSpec* CartFlipSpecs = nullptr, int32_t NumCartFlipSpecs = 0,
                                 const FSledVertProbe* VertProbe = nullptr);

} // namespace CupSled::Core
