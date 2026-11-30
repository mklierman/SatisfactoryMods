// Contract:
// Owns: Pure ISO C++20 combo accumulator, multiplier, grace window, auto-banking, and wipeout reset logic.
// Inputs: FSledSimState + physics trick events + delta time.
// Outputs: Updated FSledComboState with active trick chain string, multiplier, base points, and session score.
// Invariants: Zero UE/Win headers; Wipeout clears active combo and preserves SessionScore.
// Dependencies: Core/SledTypes.h, Core/SledTrickCatalog.h, <cstdint>, <string>, <vector>.

#pragma once

#include "Core/SledTrickCatalog.h"
#include "Core/SledTypes.h"

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace CupSled::Core
{

struct FComboEntry
{
	std::string Name;
	int32_t Count = 1;
	bool bIsSpinUpgradeSlot = false;
};

struct FSledComboState
{
	bool bComboActive = false;
	int32_t BasePoints = 0;
	int32_t Multiplier = 0;
	int32_t SessionScore = 0;
	double GraceTimerSec = 0.0;
	double GraceMaxSec = 2.25;
	double BannerTimerSec = 0.0;
	bool bLastBannerWipeout = false;
	int32_t LastBankedPoints = 0;
	std::string LandmarkBannerText;
	double LandmarkBannerTimerSec = 0.0;

	uint8_t CurrentGrabId = 0;
	double CurrentGrabHoldSec = 0.0;
	bool bCurrentGrabScored = false;

	uint8_t CurrentGrindId = 0;
	EGrindSurfaceKind CurrentGrindSurface = EGrindSurfaceKind::None;
	double CurrentGrindHoldSec = 0.0;
	bool bCurrentGrindScored = false;
	double GrindPointFrac = 0.0;

	int32_t LastAirFrontflips = 0;
	int32_t LastAirBackflips = 0;
	int32_t LastAirRolls = 0;
	int32_t LastAirSpinHalves = 0;

	double SwitchBonusMultiplier = 1.25;
	bool bAirLaunchedRegular = true;
	std::unordered_map<std::string, int32_t> TrickUseCounts;

	std::vector<FComboEntry> Entries;
	std::string ActiveTrickLine;
};

void StepSledCombo(const FSledSimState& SimState, const std::vector<FSledTrickEvent>& Events, double Dt,
                   FSledComboState& InOutCombo, const FSledTrickCatalog* Catalog = nullptr);

void PushLandmarkBonusToCombo(FSledComboState& InOutCombo, const std::string& LandmarkTitle, int32_t BonusPoints);

} // namespace CupSled::Core
