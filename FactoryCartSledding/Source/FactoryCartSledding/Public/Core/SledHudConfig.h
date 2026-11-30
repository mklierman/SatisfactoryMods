// Contract:
// Owns: Pure ISO C++20 Tricks HUD layout/theme/appearance config and Vanilla UI hiding toggles.
// Inputs: Plain numeric/bool/enum values or string names from UI/JSON deserializers.
// Outputs: Validated FSledHudStyleConfig with bounded offsets, scales, font sizes, and colors.
// Invariants: Zero UE headers, zero Windows headers, zero UE/Win macro collisions; ClampAndSanitize guarantees finite bounds.
// Dependencies: Core/SledTypes.h, <algorithm>, <cctype>, <cmath>, <cstdint>, <string>.

#pragma once

#include "Core/SledTypes.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <string>

namespace CupSled::Core
{

enum class EHudAnchorPreset : uint8_t
{
	TopLeft = 0,
	TopCenter,
	TopRight,
	CenterLeft,
	Center,
	CenterRight,
	BottomLeft,
	BottomCenter,
	BottomRight
};

enum class EHudThemePreset : uint8_t
{
	ClassicMinimal = 0,
	ArcadeCard,
	NeonSSX,
	FicsitIndustrial,
	Custom
};

struct FSledHudStyleConfig
{
	// Position & Size
	EHudAnchorPreset Anchor = EHudAnchorPreset::BottomCenter;
	double OffsetX = 0.0;
	double OffsetY = -128.0;
	double Scale = 1.0;

	// Appearance & Colors
	EHudThemePreset Theme = EHudThemePreset::ClassicMinimal;
	double Opacity = 1.0;
	double BackgroundAlpha = 0.0;
	int32_t OutlineThickness = 2;
	int32_t ScoreFontSize = 28;
	int32_t ChainFontSize = 18;
	DVec3 ScoreColorRgb{1.0, 1.0, 1.0};
	DVec3 ChainColorRgb{0.94, 0.96, 1.0};
	DVec3 AccentColorRgb{1.0, 0.68, 0.16};
	DVec3 WipeoutColorRgb{0.95, 0.25, 0.25};
	DVec3 BackgroundColorRgb{0.05, 0.06, 0.08};

	// Trick HUD Element Visibility
	bool bShowTrickHud = true;
	bool bShowTrickChain = true;
	bool bShowGraceBar = true;
	bool bShowLandmarkBanner = true;
	bool bShowSessionScoreWhenIdle = true;
	bool bShowSpeedometer = true;
	bool bShowSwitchIndicator = true;
	bool bShowControlsOverlay = false;

	// Vanilla Satisfactory UI Hiding (while riding a sled)
	bool bHideVanillaTooltips = true;
	bool bHideVanillaVehicleHud = true;
	bool bHideVanillaCompass = true;
	bool bHideVanillaCrosshair = true;
	bool bHideVanillaSideHud = true;
	bool bHideAllVanillaHud = true;

	void ClampAndSanitize()
	{
		auto SanDbl = [](double& Val, double Fallback, double Lo, double Hi)
		{
			if (!std::isfinite(Val))
			{
				Val = Fallback;
			}
			Val = std::clamp(Val, Lo, Hi);
		};
		auto SanRgb = [](DVec3& Rgb, const DVec3& Fallback)
		{
			if (!std::isfinite(Rgb.X))
			{
				Rgb.X = Fallback.X;
			}
			if (!std::isfinite(Rgb.Y))
			{
				Rgb.Y = Fallback.Y;
			}
			if (!std::isfinite(Rgb.Z))
			{
				Rgb.Z = Fallback.Z;
			}
			Rgb.X = std::clamp(Rgb.X, 0.0, 1.0);
			Rgb.Y = std::clamp(Rgb.Y, 0.0, 1.0);
			Rgb.Z = std::clamp(Rgb.Z, 0.0, 1.0);
		};

		if (static_cast<uint8_t>(Anchor) > static_cast<uint8_t>(EHudAnchorPreset::BottomRight))
		{
			Anchor = EHudAnchorPreset::BottomCenter;
		}
		if (static_cast<uint8_t>(Theme) > static_cast<uint8_t>(EHudThemePreset::Custom))
		{
			Theme = EHudThemePreset::ClassicMinimal;
		}

		SanDbl(OffsetX, 0.0, -960.0, 960.0);
		SanDbl(OffsetY, -128.0, -540.0, 540.0);
		SanDbl(Scale, 1.0, 0.5, 2.5);
		SanDbl(Opacity, 1.0, 0.15, 1.0);
		SanDbl(BackgroundAlpha, 0.0, 0.0, 0.95);

		OutlineThickness = std::clamp(OutlineThickness, 0, 6);
		ScoreFontSize = std::clamp(ScoreFontSize, 14, 56);
		ChainFontSize = std::clamp(ChainFontSize, 10, 36);

		SanRgb(ScoreColorRgb, {1.0, 1.0, 1.0});
		SanRgb(ChainColorRgb, {0.94, 0.96, 1.0});
		SanRgb(AccentColorRgb, {1.0, 0.68, 0.16});
		SanRgb(WipeoutColorRgb, {0.95, 0.25, 0.25});
		SanRgb(BackgroundColorRgb, {0.05, 0.06, 0.08});
	}
};

inline void ApplyHudThemePreset(FSledHudStyleConfig& Cfg, EHudThemePreset Preset)
{
	Cfg.Theme = Preset;
	switch (Preset)
	{
	case EHudThemePreset::ClassicMinimal:
		Cfg.Opacity = 1.0;
		Cfg.BackgroundAlpha = 0.0;
		Cfg.OutlineThickness = 2;
		Cfg.ScoreFontSize = 28;
		Cfg.ChainFontSize = 18;
		Cfg.ScoreColorRgb = {1.0, 1.0, 1.0};
		Cfg.ChainColorRgb = {0.94, 0.96, 1.0};
		Cfg.AccentColorRgb = {1.0, 0.68, 0.16};
		Cfg.WipeoutColorRgb = {0.95, 0.25, 0.25};
		Cfg.BackgroundColorRgb = {0.05, 0.06, 0.08};
		break;
	case EHudThemePreset::ArcadeCard:
		Cfg.Opacity = 1.0;
		Cfg.BackgroundAlpha = 0.72;
		Cfg.OutlineThickness = 2;
		Cfg.ScoreFontSize = 28;
		Cfg.ChainFontSize = 18;
		Cfg.ScoreColorRgb = {1.0, 0.95, 0.70};
		Cfg.ChainColorRgb = {0.96, 0.98, 1.0};
		Cfg.AccentColorRgb = {0.98, 0.58, 0.14};
		Cfg.WipeoutColorRgb = {1.0, 0.28, 0.28};
		Cfg.BackgroundColorRgb = {0.04, 0.05, 0.09};
		break;
	case EHudThemePreset::NeonSSX:
		Cfg.Opacity = 1.0;
		Cfg.BackgroundAlpha = 0.58;
		Cfg.OutlineThickness = 2;
		Cfg.ScoreFontSize = 30;
		Cfg.ChainFontSize = 18;
		Cfg.ScoreColorRgb = {0.18, 0.95, 1.0};
		Cfg.ChainColorRgb = {1.0, 0.42, 0.88};
		Cfg.AccentColorRgb = {0.35, 1.0, 0.65};
		Cfg.WipeoutColorRgb = {1.0, 0.20, 0.42};
		Cfg.BackgroundColorRgb = {0.03, 0.04, 0.12};
		break;
	case EHudThemePreset::FicsitIndustrial:
		Cfg.Opacity = 1.0;
		Cfg.BackgroundAlpha = 0.80;
		Cfg.OutlineThickness = 2;
		Cfg.ScoreFontSize = 26;
		Cfg.ChainFontSize = 17;
		Cfg.ScoreColorRgb = {0.98, 0.62, 0.12};
		Cfg.ChainColorRgb = {0.92, 0.94, 0.97};
		Cfg.AccentColorRgb = {0.98, 0.58, 0.14};
		Cfg.WipeoutColorRgb = {0.95, 0.24, 0.20};
		Cfg.BackgroundColorRgb = {0.08, 0.08, 0.09};
		break;
	case EHudThemePreset::Custom:
	default:
		break;
	}
	Cfg.ClampAndSanitize();
}

inline const char* GetHudAnchorName(EHudAnchorPreset Anchor)
{
	switch (Anchor)
	{
	case EHudAnchorPreset::TopLeft:
		return "TopLeft";
	case EHudAnchorPreset::TopCenter:
		return "TopCenter";
	case EHudAnchorPreset::TopRight:
		return "TopRight";
	case EHudAnchorPreset::CenterLeft:
		return "CenterLeft";
	case EHudAnchorPreset::Center:
		return "Center";
	case EHudAnchorPreset::CenterRight:
		return "CenterRight";
	case EHudAnchorPreset::BottomLeft:
		return "BottomLeft";
	case EHudAnchorPreset::BottomCenter:
		return "BottomCenter";
	case EHudAnchorPreset::BottomRight:
		return "BottomRight";
	default:
		return "BottomCenter";
	}
}

inline bool ParseHudAnchor(const std::string& Str, EHudAnchorPreset& OutAnchor)
{
	std::string Lower = Str;
	for (char& Ch : Lower)
	{
		Ch = static_cast<char>(std::tolower(static_cast<unsigned char>(Ch)));
	}
	for (uint8_t i = 0; i <= static_cast<uint8_t>(EHudAnchorPreset::BottomRight); ++i)
	{
		const auto Candidate = static_cast<EHudAnchorPreset>(i);
		std::string Ref = GetHudAnchorName(Candidate);
		for (char& Ch : Ref)
		{
			Ch = static_cast<char>(std::tolower(static_cast<unsigned char>(Ch)));
		}
		if (Ref == Lower)
		{
			OutAnchor = Candidate;
			return true;
		}
	}
	return false;
}

inline const char* GetHudThemeName(EHudThemePreset Theme)
{
	switch (Theme)
	{
	case EHudThemePreset::ClassicMinimal:
		return "ClassicMinimal";
	case EHudThemePreset::ArcadeCard:
		return "ArcadeCard";
	case EHudThemePreset::NeonSSX:
		return "NeonSSX";
	case EHudThemePreset::FicsitIndustrial:
		return "FicsitIndustrial";
	case EHudThemePreset::Custom:
		return "Custom";
	default:
		return "ClassicMinimal";
	}
}

inline bool ParseHudTheme(const std::string& Str, EHudThemePreset& OutTheme)
{
	std::string Lower = Str;
	for (char& Ch : Lower)
	{
		Ch = static_cast<char>(std::tolower(static_cast<unsigned char>(Ch)));
	}
	for (uint8_t i = 0; i <= static_cast<uint8_t>(EHudThemePreset::Custom); ++i)
	{
		const auto Candidate = static_cast<EHudThemePreset>(i);
		std::string Ref = GetHudThemeName(Candidate);
		for (char& Ch : Ref)
		{
			Ch = static_cast<char>(std::tolower(static_cast<unsigned char>(Ch)));
		}
		if (Ref == Lower)
		{
			OutTheme = Candidate;
			return true;
		}
	}
	return false;
}

} // namespace CupSled::Core
