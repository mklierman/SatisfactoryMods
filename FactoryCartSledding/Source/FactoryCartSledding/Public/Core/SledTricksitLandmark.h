// Contract:
// Owns: Pure ISO C++20 evaluation for Tricksit Cam landmark bonus zones (pipes, beams, gaps, grabs/flips).
// Inputs: Sled world position, FSledSimState, FSledComboState, placed landmark definitions, dt.
// Outputs: Triggered FTricksitTriggerEvent entries + updated cooldown/gap tracker state.
// Invariants: Zero UE headers, zero Windows headers, cooldown & wipeout guards prevent spam.
// Dependencies: Core/SledCombo.h, Core/SledTypes.h, Core/SledTrickCatalog.h, <cstdint>, <string>, <unordered_map>, <vector>.

#pragma once

#include "Core/SledCombo.h"
#include "Core/SledTypes.h"

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace CupSled::Core
{

enum class ETricksitCondition : uint8_t
{
	AnyTrick = 0,
	AnyGrind = 1,
	GrindPipe = 2,
	GrindBeam = 3,
	JumpGap = 4,
	AirFlipOrGrab = 5
};

enum class ETricksitGapRole : uint8_t
{
	Single = 0,
	GapStartA = 1,
	GapEndB = 2
};

inline const char* GetTricksitConditionLabel(ETricksitCondition Cond)
{
	switch (Cond)
	{
	case ETricksitCondition::AnyTrick:
		return "Any Trick";
	case ETricksitCondition::AnyGrind:
		return "Any Grind";
	case ETricksitCondition::GrindPipe:
		return "Grind Pipe";
	case ETricksitCondition::GrindBeam:
		return "Grind Beam";
	case ETricksitCondition::JumpGap:
		return "Jump Gap";
	case ETricksitCondition::AirFlipOrGrab:
		return "Air Flip / Grab";
	default:
		return "Any Trick";
	}
}

inline const char* GetTricksitConditionLabel(uint8_t ConditionValue)
{
	return GetTricksitConditionLabel(static_cast<ETricksitCondition>(ConditionValue));
}

struct FTricksitLandmarkDef
{
	uint32_t Id = 0;
	std::string Name;
	int32_t BonusPoints = 1000;
	ETricksitCondition Condition = ETricksitCondition::AnyTrick;
	DVec3 Position{};
	double RadiusCm = 800.0;
	double CooldownSec = 6.0;
	std::string GapPairTag;
	ETricksitGapRole GapRole = ETricksitGapRole::Single;
	double VisibleDistanceCm = 6500.0;
	bool bHiddenUntilDiscovered = false;
};

struct FTricksitTriggerEvent
{
	uint32_t LandmarkId = 0;
	std::string DisplayTitle;
	int32_t BonusPoints = 0;
};

struct FTricksitTrackerState
{
	std::unordered_map<uint32_t, double> Cooldowns;
	std::unordered_map<std::string, double> ActiveGapATags;

	void Reset()
	{
		Cooldowns.clear();
		ActiveGapATags.clear();
	}
};

std::vector<FTricksitTriggerEvent> StepTricksitLandmarks(const DVec3& SledPos, const FSledSimState& SimState,
                                                         const FSledComboState& ComboState,
                                                         const std::vector<FTricksitLandmarkDef>& Landmarks, double Dt,
                                                         FTricksitTrackerState& InOutTracker,
                                                         const FSledTrickCatalog* Catalog = nullptr);

} // namespace CupSled::Core
