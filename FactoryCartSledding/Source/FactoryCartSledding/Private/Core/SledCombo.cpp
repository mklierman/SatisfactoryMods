#include "Core/SledCombo.h"
#include "Core/SledMath.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace CupSled::Core
{

namespace
{

std::string StripSwitchPrefix(const std::string& Name)
{
	static constexpr char kSwitchPrefix[] = "Switch ";
	constexpr size_t kPrefixLen = sizeof(kSwitchPrefix) - 1;
	if (Name.rfind(kSwitchPrefix, 0) == 0)
	{
		return Name.substr(kPrefixLen);
	}
	return Name;
}

int32_t ScaleSwitchPoints(int32_t BasePts, bool bIsSwitch, double SwitchMultiplier)
{
	const int32_t SafeBase = std::max(0, BasePts);
	if (!bIsSwitch)
	{
		return SafeBase;
	}
	const double SafeMult = std::clamp(SwitchMultiplier, 1.0, 2.5);
	return static_cast<int32_t>(std::llround(static_cast<double>(SafeBase) * SafeMult));
}

void RebuildActiveTrickLine(FSledComboState& Combo)
{
	if (Combo.Entries.empty())
	{
		Combo.ActiveTrickLine.clear();
		return;
	}

	constexpr size_t kMaxShown = 2;
	const size_t StartIdx = (Combo.Entries.size() > kMaxShown) ? (Combo.Entries.size() - kMaxShown) : 0;

	std::string Out;
	for (size_t i = StartIdx; i < Combo.Entries.size(); ++i)
	{
		if (i > StartIdx)
		{
			Out += " + ";
		}
		Out += Combo.Entries[i].Name;
		if (Combo.Entries[i].Count > 1)
		{
			Out += " x" + std::to_string(Combo.Entries[i].Count);
		}
	}
	Combo.ActiveTrickLine = std::move(Out);
}

void PushTrickToCombo(FSledComboState& Combo, const std::string& RawName, int32_t RawPoints, bool bIsSwitch = false,
                      bool bIsSpinUpgradeSlot = false)
{
	if (RawName.empty())
	{
		return;
	}

	std::string DisplayName = RawName;
	if (bIsSwitch && DisplayName.rfind("Switch ", 0) != 0)
	{
		DisplayName = "Switch " + DisplayName;
	}

	const int32_t SwitchScaledPts = ScaleSwitchPoints(RawPoints, bIsSwitch, Combo.SwitchBonusMultiplier);
	const std::string BaseKey = StripSwitchPrefix(DisplayName);
	const int32_t UseCount = ++Combo.TrickUseCounts[BaseKey];

	int32_t StalePct = 100;
	int32_t MultGain = 1;
	if (UseCount == 2)
	{
		StalePct = 75;
		MultGain = 1;
	}
	else if (UseCount == 3)
	{
		StalePct = 50;
		MultGain = 0;
	}
	else if (UseCount >= 4)
	{
		StalePct = 25;
		MultGain = 0;
	}

	const int32_t FinalPts = (SwitchScaledPts * StalePct) / 100;

	Combo.bComboActive = true;
	Combo.BasePoints += FinalPts;
	Combo.Multiplier = std::max(1, Combo.Multiplier + MultGain);
	Combo.GraceTimerSec = Combo.GraceMaxSec;

	if (!bIsSpinUpgradeSlot && !Combo.Entries.empty() && !Combo.Entries.back().bIsSpinUpgradeSlot &&
	    Combo.Entries.back().Name == DisplayName)
	{
		Combo.Entries.back().Count += 1;
	}
	else
	{
		Combo.Entries.push_back({DisplayName, 1, bIsSpinUpgradeSlot});
	}
	RebuildActiveTrickLine(Combo);
}

void GetSpinLabelAndPoints(int32_t HalfTurns, const FFlipTrickConfig& Cfg, std::string& OutName, int32_t& OutPts)
{
	if (HalfTurns <= 1)
	{
		OutName = Cfg.Spin180Name;
		OutPts = Cfg.Spin180Points;
	}
	else if (HalfTurns == 2)
	{
		OutName = Cfg.Spin360Name;
		OutPts = Cfg.Spin360Points;
	}
	else if (HalfTurns == 3)
	{
		OutName = Cfg.Spin540Name;
		OutPts = Cfg.Spin540Points;
	}
	else
	{
		OutName = Cfg.Spin720PlusName;
		OutPts = Cfg.Spin720PlusPoints;
	}
}

void ResetAirCounters(FSledComboState& Combo)
{
	Combo.LastAirFrontflips = 0;
	Combo.LastAirBackflips = 0;
	Combo.LastAirRolls = 0;
	Combo.LastAirSpinHalves = 0;
	Combo.CurrentGrabId = 0;
	Combo.CurrentGrabHoldSec = 0.0;
	Combo.bCurrentGrabScored = false;
}

void ClearActiveCombo(FSledComboState& Combo)
{
	Combo.bComboActive = false;
	Combo.BasePoints = 0;
	Combo.Multiplier = 0;
	Combo.GraceTimerSec = 0.0;
	Combo.CurrentGrabId = 0;
	Combo.CurrentGrabHoldSec = 0.0;
	Combo.bCurrentGrabScored = false;
	Combo.CurrentGrindId = 0;
	Combo.CurrentGrindSurface = EGrindSurfaceKind::None;
	Combo.CurrentGrindHoldSec = 0.0;
	Combo.bCurrentGrindScored = false;
	Combo.GrindPointFrac = 0.0;
	Combo.bAirLaunchedRegular = true;
	Combo.TrickUseCounts.clear();
	ResetAirCounters(Combo);
	Combo.Entries.clear();
	Combo.ActiveTrickLine.clear();
}

} // namespace

void StepSledCombo(const FSledSimState& SimState, const std::vector<FSledTrickEvent>& Events, double RawDt,
                   FSledComboState& InOutCombo, const FSledTrickCatalog* Catalog)
{
	const double Dt = ClampValue(RawDt, 0.0, 0.25);
	InOutCombo.BannerTimerSec = std::max(0.0, InOutCombo.BannerTimerSec - Dt);
	InOutCombo.LandmarkBannerTimerSec = std::max(0.0, InOutCombo.LandmarkBannerTimerSec - Dt);

	const FSledTrickCatalog& ActiveCatalog = Catalog ? *Catalog : GetDefaultTrickCatalog();
	const FFlipTrickConfig& FlipCfg = ActiveCatalog.FlipConfig;

	for (const FSledTrickEvent& Ev : Events)
	{
		const bool bEvSwitch = Ev.bSwitchStance || SimState.bRidingSwitch;
		if (Ev.Type == ETrickEventType::Bailed)
		{
			ClearActiveCombo(InOutCombo);
			InOutCombo.bLastBannerWipeout = true;
			InOutCombo.BannerTimerSec = 1.8;
			return;
		}
		if (Ev.Type == ETrickEventType::AirborneStart)
		{
			ResetAirCounters(InOutCombo);
			InOutCombo.bAirLaunchedRegular = !SimState.bRidingSwitch;
			if (InOutCombo.bComboActive)
			{
				InOutCombo.GraceTimerSec = InOutCombo.GraceMaxSec;
			}
		}
		else if (Ev.Type == ETrickEventType::GrindStart)
		{
			ResetAirCounters(InOutCombo);
			InOutCombo.CurrentGrindId = 0;
			InOutCombo.CurrentGrindSurface = EGrindSurfaceKind::None;
			InOutCombo.CurrentGrindHoldSec = 0.0;
			InOutCombo.bCurrentGrindScored = false;
			InOutCombo.GrindPointFrac = 0.0;
			if (InOutCombo.bComboActive)
			{
				InOutCombo.GraceTimerSec = InOutCombo.GraceMaxSec;
			}
		}
		else if (Ev.Type == ETrickEventType::GrindEnd)
		{
			InOutCombo.CurrentGrindId = 0;
			InOutCombo.CurrentGrindSurface = EGrindSurfaceKind::None;
			InOutCombo.CurrentGrindHoldSec = 0.0;
			InOutCombo.bCurrentGrindScored = false;
			InOutCombo.GrindPointFrac = 0.0;
			ResetAirCounters(InOutCombo);
			if (InOutCombo.bComboActive)
			{
				InOutCombo.GraceTimerSec = InOutCombo.GraceMaxSec;
			}
		}
		else if (Ev.Type == ETrickEventType::FlipMilestone)
		{
			while (Ev.Frontflips > InOutCombo.LastAirFrontflips)
			{
				PushTrickToCombo(InOutCombo, FlipCfg.FrontflipName, FlipCfg.FrontflipPoints, bEvSwitch);
				++InOutCombo.LastAirFrontflips;
			}
			while (Ev.Backflips > InOutCombo.LastAirBackflips)
			{
				PushTrickToCombo(InOutCombo, FlipCfg.BackflipName, FlipCfg.BackflipPoints, bEvSwitch);
				++InOutCombo.LastAirBackflips;
			}
			while (Ev.BarrelRolls > InOutCombo.LastAirRolls)
			{
				PushTrickToCombo(InOutCombo, FlipCfg.BarrelRollName, FlipCfg.BarrelRollPoints, bEvSwitch);
				++InOutCombo.LastAirRolls;
			}
			if (Ev.SpinHalfTurns > InOutCombo.LastAirSpinHalves)
			{
				std::string NewSpinName;
				int32_t NewSpinPts = 0;
				GetSpinLabelAndPoints(Ev.SpinHalfTurns, FlipCfg, NewSpinName, NewSpinPts);

				if (InOutCombo.LastAirSpinHalves == 0)
				{
					PushTrickToCombo(InOutCombo, NewSpinName, NewSpinPts, bEvSwitch, true);
				}
				else
				{
					std::string OldName;
					int32_t OldPts = 0;
					GetSpinLabelAndPoints(InOutCombo.LastAirSpinHalves, FlipCfg, OldName, OldPts);
					const int32_t DeltaPts = ScaleSwitchPoints(std::max(0, NewSpinPts - OldPts), bEvSwitch,
					                                           InOutCombo.SwitchBonusMultiplier);
					InOutCombo.BasePoints += DeltaPts;
					InOutCombo.GraceTimerSec = InOutCombo.GraceMaxSec;
					const std::string DisplaySpin =
					    (bEvSwitch && NewSpinName.rfind("Switch ", 0) != 0) ? ("Switch " + NewSpinName) : NewSpinName;
					for (auto It = InOutCombo.Entries.rbegin(); It != InOutCombo.Entries.rend(); ++It)
					{
						if (It->bIsSpinUpgradeSlot)
						{
							It->Name = DisplaySpin;
							break;
						}
					}
					RebuildActiveTrickLine(InOutCombo);
				}
				InOutCombo.LastAirSpinHalves = Ev.SpinHalfTurns;
			}
		}
		else if (Ev.Type == ETrickEventType::CartFlipCaught)
		{
			if (const FCartFlipTrickDef* CartFlip = FindCartFlipTrickById(ActiveCatalog, Ev.CartFlipId))
			{
				if (!CartFlip->Name.empty())
				{
					const int32_t Rots = std::max(1, Ev.CartFlipRotations);
					std::string FlipLabel = CartFlip->Name;
					if (Rots == 2)
					{
						FlipLabel = "Double " + FlipLabel;
					}
					else if (Rots == 3)
					{
						FlipLabel = "Triple " + FlipLabel;
					}
					else if (Rots > 3)
					{
						FlipLabel = std::to_string(Rots) + "x " + FlipLabel;
					}
					const int32_t CatchBonus = Ev.bCleanCatch ? 100 : 0;
					PushTrickToCombo(InOutCombo, FlipLabel, CartFlip->Points * Rots + CatchBonus, bEvSwitch);
				}
			}
		}
		else if (Ev.Type == ETrickEventType::Landed)
		{
			if (InOutCombo.bComboActive && Ev.LandingQuality != ELandingQuality::Bail && Ev.bSwitchStance &&
			    InOutCombo.bAirLaunchedRegular)
			{
				PushTrickToCombo(InOutCombo, "Switch Landing", 150, false);
			}
			ResetAirCounters(InOutCombo);
		}
		else if (Ev.Type == ETrickEventType::Revert)
		{
			PushTrickToCombo(InOutCombo, "Revert", 150, false);
			InOutCombo.GraceTimerSec = InOutCombo.GraceMaxSec;
		}
	}

	if (SimState.bIsWipedOut)
	{
		if (InOutCombo.bComboActive)
		{
			ClearActiveCombo(InOutCombo);
			InOutCombo.bLastBannerWipeout = true;
			InOutCombo.BannerTimerSec = 1.8;
		}
		return;
	}

	// Track active C Grab while airborne
	if (SimState.bEffectivelyAirborne)
	{
		if (SimState.ActiveGrabTrickId != InOutCombo.CurrentGrabId)
		{
			InOutCombo.CurrentGrabId = SimState.ActiveGrabTrickId;
			InOutCombo.CurrentGrabHoldSec = 0.0;
			InOutCombo.bCurrentGrabScored = false;
		}
		if (InOutCombo.CurrentGrabId != 0)
		{
			InOutCombo.CurrentGrabHoldSec += Dt;
			if (!InOutCombo.bCurrentGrabScored && InOutCombo.CurrentGrabHoldSec >= 0.26)
			{
				if (const FGrabTrickDef* Grab = FindGrabTrickById(ActiveCatalog, InOutCombo.CurrentGrabId))
				{
					if (!Grab->Name.empty())
					{
						PushTrickToCombo(InOutCombo, Grab->Name, Grab->Points, SimState.bRidingSwitch);
					}
				}
				InOutCombo.bCurrentGrabScored = true;
			}
		}
	}
	else
	{
		InOutCombo.CurrentGrabId = 0;
		InOutCombo.CurrentGrabHoldSec = 0.0;
		InOutCombo.bCurrentGrabScored = false;
	}

	// Track active Ctrl Grind stance + secret surface modifier + continuous points/sec
	if (SimState.bIsGrinding)
	{
		if (SimState.ActiveGrindTrickId != InOutCombo.CurrentGrindId ||
		    SimState.Trick.GrindSurface != InOutCombo.CurrentGrindSurface)
		{
			InOutCombo.CurrentGrindId = SimState.ActiveGrindTrickId;
			InOutCombo.CurrentGrindSurface = SimState.Trick.GrindSurface;
			InOutCombo.CurrentGrindHoldSec = 0.0;
			InOutCombo.bCurrentGrindScored = false;
		}
		if (InOutCombo.CurrentGrindId != 0)
		{
			InOutCombo.CurrentGrindHoldSec += Dt;
			if (const FGrindTrickDef* Grind = FindGrindTrickById(ActiveCatalog, InOutCombo.CurrentGrindId))
			{
				const FGrindSurfaceModifier* SurfMod =
				    FindGrindSurfaceModifier(ActiveCatalog, InOutCombo.CurrentGrindSurface);
				if (!InOutCombo.bCurrentGrindScored && InOutCombo.CurrentGrindHoldSec >= 0.12)
				{
					std::string DisplayName = Grind->Name;
					if (DisplayName.empty())
					{
						DisplayName =
						    (SurfMod && !SurfMod->Prefix.empty()) ? (SurfMod->Prefix + " Grind") : std::string("Grind");
					}
					else if (SurfMod && !SurfMod->Prefix.empty())
					{
						DisplayName = SurfMod->Prefix + " " + DisplayName;
					}
					const int32_t InitialPts =
					    std::max(50, Grind->PointsPerSec / 2) + (SurfMod ? SurfMod->BonusPoints : 0);
					PushTrickToCombo(InOutCombo, DisplayName, InitialPts, SimState.bRidingSwitch);
					InOutCombo.bCurrentGrindScored = true;
				}
				if (InOutCombo.bCurrentGrindScored)
				{
					InOutCombo.GrindPointFrac += static_cast<double>(Grind->PointsPerSec) * Dt;
					const int32_t Whole = static_cast<int32_t>(InOutCombo.GrindPointFrac);
					if (Whole > 0)
					{
						InOutCombo.BasePoints += Whole;
						InOutCombo.GrindPointFrac -= static_cast<double>(Whole);
					}
					InOutCombo.GraceTimerSec = InOutCombo.GraceMaxSec;
				}
			}
		}
	}
	else
	{
		InOutCombo.CurrentGrindId = 0;
		InOutCombo.CurrentGrindSurface = EGrindSurfaceKind::None;
		InOutCombo.CurrentGrindHoldSec = 0.0;
		InOutCombo.bCurrentGrindScored = false;
		InOutCombo.GrindPointFrac = 0.0;
	}

	// Hold combo alive in air / grind; count down grace on ground and bank when expired
	if (SimState.bEffectivelyAirborne || SimState.bIsGrinding)
	{
		if (InOutCombo.bComboActive)
		{
			InOutCombo.GraceTimerSec = InOutCombo.GraceMaxSec;
		}
	}
	else if (InOutCombo.bComboActive)
	{
		InOutCombo.GraceTimerSec = std::max(0.0, InOutCombo.GraceTimerSec - Dt);
		if (InOutCombo.GraceTimerSec <= 0.0)
		{
			const int32_t Banked = InOutCombo.BasePoints * std::max(1, InOutCombo.Multiplier);
			InOutCombo.SessionScore += Banked;
			InOutCombo.LastBankedPoints = Banked;
			InOutCombo.bLastBannerWipeout = false;
			InOutCombo.BannerTimerSec = 1.8;
			ClearActiveCombo(InOutCombo);
		}
	}
}

void PushLandmarkBonusToCombo(FSledComboState& InOutCombo, const std::string& LandmarkTitle, int32_t BonusPoints)
{
	if (LandmarkTitle.empty())
	{
		return;
	}
	const int32_t SafePts = std::max(0, BonusPoints);
	PushTrickToCombo(InOutCombo, LandmarkTitle, SafePts);
	InOutCombo.LandmarkBannerText = LandmarkTitle + " +" + std::to_string(SafePts);
	InOutCombo.LandmarkBannerTimerSec = 2.6;
}

} // namespace CupSled::Core
