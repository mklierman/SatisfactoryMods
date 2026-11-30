#include "Core/SledTricksitLandmark.h"
#include "Core/SledMath.h"
#include "Core/SledTrickCatalog.h"

#include <algorithm>
#include <cmath>

namespace CupSled::Core
{

namespace
{

std::string ResolveCurrentTrickLabel(const FSledSimState& SimState, const FSledComboState& ComboState,
                                     const FSledTrickCatalog& Catalog)
{
	if (SimState.bEffectivelyAirborne && SimState.ActiveCartFlipId != 0)
	{
		if (const FCartFlipTrickDef* CartFlip = FindCartFlipTrickById(Catalog, SimState.ActiveCartFlipId))
		{
			if (!CartFlip->Name.empty())
			{
				return CartFlip->Name;
			}
		}
	}
	if (SimState.bEffectivelyAirborne && SimState.ActiveGrabTrickId != 0)
	{
		if (const FGrabTrickDef* Grab = FindGrabTrickById(Catalog, SimState.ActiveGrabTrickId))
		{
			if (!Grab->Name.empty())
			{
				return Grab->Name;
			}
		}
	}
	if (SimState.bIsGrinding && SimState.ActiveGrindTrickId != 0)
	{
		if (const FGrindTrickDef* Grind = FindGrindTrickById(Catalog, SimState.ActiveGrindTrickId))
		{
			const FGrindSurfaceModifier* Mod = FindGrindSurfaceModifier(Catalog, SimState.Trick.GrindSurface);
			if (Grind->Name.empty())
			{
				return (Mod && !Mod->Prefix.empty()) ? (Mod->Prefix + " Grind") : std::string("Grind");
			}
			if (Mod && !Mod->Prefix.empty())
			{
				return Mod->Prefix + " " + Grind->Name;
			}
			return Grind->Name;
		}
	}
	if (!ComboState.Entries.empty())
	{
		return ComboState.Entries.back().Name;
	}
	return {};
}

bool HasActiveFlipOrSpin(const FSledSimState& SimState)
{
	return SimState.ActiveCartFlipId != 0 || SimState.Trick.Frontflips > 0 || SimState.Trick.Backflips > 0 ||
	       SimState.Trick.BarrelRolls > 0 || SimState.Trick.SpinHalfTurns > 0;
}

} // namespace

std::vector<FTricksitTriggerEvent> StepTricksitLandmarks(const DVec3& SledPos, const FSledSimState& SimState,
                                                         const FSledComboState& ComboState,
                                                         const std::vector<FTricksitLandmarkDef>& Landmarks,
                                                         double RawDt, FTricksitTrackerState& InOutTracker,
                                                         const FSledTrickCatalog* Catalog)
{
	std::vector<FTricksitTriggerEvent> OutEvents;
	if (!IsFiniteVec(SledPos) || Landmarks.empty())
	{
		return OutEvents;
	}

	const FSledTrickCatalog& ActiveCatalog = Catalog ? *Catalog : GetDefaultTrickCatalog();
	const double Dt = ClampValue(RawDt, 0.0, 0.25);

	// Tick cooldowns
	for (auto It = InOutTracker.Cooldowns.begin(); It != InOutTracker.Cooldowns.end();)
	{
		It->second -= Dt;
		if (It->second <= 0.0)
		{
			It = InOutTracker.Cooldowns.erase(It);
		}
		else
		{
			++It;
		}
	}

	// Gap-A markers stay armed only while airborne/mid-jump and expire on ground or wipeout.
	if (SimState.bIsWipedOut ||
	    (!SimState.bEffectivelyAirborne && !SimState.bIsGrinding && SimState.TimeSinceGroundedSec <= 0.05))
	{
		InOutTracker.ActiveGapATags.clear();
	}
	else
	{
		for (auto It = InOutTracker.ActiveGapATags.begin(); It != InOutTracker.ActiveGapATags.end();)
		{
			It->second -= Dt;
			if (It->second <= 0.0)
			{
				It = InOutTracker.ActiveGapATags.erase(It);
			}
			else
			{
				++It;
			}
		}
	}

	if (SimState.bIsWipedOut)
	{
		return OutEvents;
	}

	const std::string ActiveTrickLabel = ResolveCurrentTrickLabel(SimState, ComboState, ActiveCatalog);
	const bool bAirborneOrRecentLaunch =
	    SimState.bEffectivelyAirborne || (!SimState.bGrounded && SimState.TimeSinceGroundedSec <= 0.25);

	for (const FTricksitLandmarkDef& Def : Landmarks)
	{
		if (Def.Id == 0 || Def.RadiusCm <= 1.0)
		{
			continue;
		}
		const double DistSq = LengthSq(Sub(SledPos, Def.Position));
		if (DistSq > Def.RadiusCm * Def.RadiusCm)
		{
			continue;
		}

		// Handle GapStartA arming before cooldown check
		if (Def.Condition == ETricksitCondition::JumpGap && Def.GapRole == ETricksitGapRole::GapStartA)
		{
			if (!Def.GapPairTag.empty() && bAirborneOrRecentLaunch)
			{
				InOutTracker.ActiveGapATags[Def.GapPairTag] = 8.0;
			}
			continue;
		}

		if (InOutTracker.Cooldowns.find(Def.Id) != InOutTracker.Cooldowns.end())
		{
			continue;
		}

		bool bMatched = false;
		switch (Def.Condition)
		{
		case ETricksitCondition::AnyTrick:
			bMatched =
			    SimState.bIsGrinding ||
			    (SimState.bEffectivelyAirborne && (SimState.ActiveGrabTrickId != 0 || HasActiveFlipOrSpin(SimState))) ||
			    ComboState.bComboActive;
			break;
		case ETricksitCondition::AnyGrind:
			bMatched = SimState.bIsGrinding;
			break;
		case ETricksitCondition::GrindPipe:
			bMatched = SimState.bIsGrinding && (SimState.Trick.GrindSurface == EGrindSurfaceKind::Pipeline);
			break;
		case ETricksitCondition::GrindBeam:
			bMatched = SimState.bIsGrinding && (SimState.Trick.GrindSurface == EGrindSurfaceKind::Beam);
			break;
		case ETricksitCondition::JumpGap:
			if (Def.GapRole == ETricksitGapRole::GapEndB)
			{
				if (!Def.GapPairTag.empty() && SimState.bEffectivelyAirborne)
				{
					const auto TagIt = InOutTracker.ActiveGapATags.find(Def.GapPairTag);
					if (TagIt != InOutTracker.ActiveGapATags.end())
					{
						bMatched = true;
						InOutTracker.ActiveGapATags.erase(TagIt);
					}
				}
			}
			else
			{
				bMatched = SimState.bEffectivelyAirborne && (SimState.AirTimeSec >= 0.25);
			}
			break;
		case ETricksitCondition::AirFlipOrGrab:
			bMatched =
			    SimState.bEffectivelyAirborne && (SimState.ActiveGrabTrickId != 0 || HasActiveFlipOrSpin(SimState));
			break;
		default:
			break;
		}

		if (!bMatched)
		{
			continue;
		}

		InOutTracker.Cooldowns[Def.Id] = std::max(0.5, Def.CooldownSec);

		const std::string BaseName = Def.Name.empty() ? std::string("Tricksit Spot") : Def.Name;
		std::string Title = BaseName;
		if (!ActiveTrickLabel.empty() && ActiveTrickLabel.find(BaseName) == std::string::npos)
		{
			Title += " + " + ActiveTrickLabel;
		}

		OutEvents.push_back({Def.Id, std::move(Title), std::max(0, Def.BonusPoints)});
	}

	return OutEvents;
}

} // namespace CupSled::Core
