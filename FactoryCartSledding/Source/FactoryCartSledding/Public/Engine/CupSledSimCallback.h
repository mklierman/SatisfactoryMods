#pragma once

#include "CoreMinimal.h"
#include "Chaos/SimCallbackInput.h"
#include "Chaos/SimCallbackObject.h"
#include "Core/SledTypes.h"

namespace Chaos
{
class FSingleParticlePhysicsProxy;
}

struct FCupSledVehicleSimPacket
{
	Chaos::FSingleParticlePhysicsProxy* Proxy = nullptr;
	uint32 SledId = 0;
	CupSled::Core::FSledInputState Input{};
	CupSled::Core::FSledGroundProbe Probes[5]{};
	CupSled::Core::FSledVertProbe VertProbe{};
	CupSled::Core::FSledGrindSample GrindSample{};
	CupSled::Core::FSledTuningConfig Config{};
	CupSled::Core::FCartFlipSpinSpec CartFlipSpecs[9]{};
	int32 NumCartFlipSpecs = 0;
	double GravityZCmPerSec2 = -980.0;
	bool bHasDriver = false;
	bool bSubmergedInWater = false;
	bool bForceResetState = false;
};

struct FCupSledSimInput : public Chaos::FSimCallbackInput
{
	TArray<FCupSledVehicleSimPacket> Packets;
	TArray<uint32> RemovedSledIds;

	void Reset()
	{
		Packets.Reset();
		RemovedSledIds.Reset();
	}
};

struct FCupSledVehicleSimResult
{
	uint32 SledId = 0;
	CupSled::Core::FSledSimState SimState{};
	double VisualBankAngleDeg = 0.0;
	float SimDt = 0.0f;
	TArray<CupSled::Core::FSledTrickEvent> Events;
};

struct FCupSledSimOutput : public Chaos::FSimCallbackOutput
{
	TArray<FCupSledVehicleSimResult> Results;

	void Reset()
	{
		Results.Reset();
	}
};

/**
 * Runs deterministic Core snowboard physics directly on the Chaos rigid body handle
 * inside PreSimulate so forces, torques, impulses, and trick events integrate cleanly.
 */
class FCupSledSimCallback final
    : public Chaos::TSimCallbackObject<FCupSledSimInput, FCupSledSimOutput, Chaos::ESimCallbackOptions::Presimulate>
{
  public:
	virtual FName GetFNameForStatId() const override;

  protected:
	virtual void OnPreSimulate_Internal() override;

  private:
	TMap<uint32, CupSled::Core::FSledSimState> SimStates;
};
