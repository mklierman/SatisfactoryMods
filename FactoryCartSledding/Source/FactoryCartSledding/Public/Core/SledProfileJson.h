// Contract:
// Owns: Pure ISO C++20 full editor profile bundle (Tuning + TrickCatalog + Keybinds + exported WorldTricksitLandmarks)
//       and JSON serializer/deserializer supporting v1..v9 profiles, v1 tricks.json, and v1 tuning config JSONs.
// Inputs: FSledFullProfile for export/save; arbitrary JSON strings for import.
// Outputs: Deterministic JSON strings and parsed FSledFullProfileParseResult with clamped bounds.
// Invariants: Zero UE/Win headers; missing fields fall back cleanly to defaults so partial imports work seamlessly.
// Dependencies: Core/SledTypes.h, Core/SledTrickCatalog.h, Core/SledKeybinds.h, Core/SledTricksitLandmark.h, <string>, <vector>.

#pragma once

#include "Core/SledHudConfig.h"
#include "Core/SledKeybinds.h"
#include "Core/SledTrickCatalog.h"
#include "Core/SledTricksitLandmark.h"
#include "Core/SledTypes.h"

#include <cstdint>
#include <string>
#include <vector>

namespace CupSled::Core
{

struct FSledFullProfile
{
	static constexpr int32_t CurrentSchemaVersion = 10;

	int32_t SchemaVersion = CurrentSchemaVersion;
	FSledTuningConfig Tuning{};
	FSledTrickCatalog Tricks = MakeDefaultTrickCatalog();
	FSledKeybindConfig Keybinds{};
	FSledHudStyleConfig HudStyle{};
};

struct FSledProfileParseResult
{
	bool bOk = false;
	FSledFullProfile Profile{};
	std::string Error;
};

// Serializes the complete profile for saving/exporting. When Landmarks is non-null, includes a WorldTricksitLandmarks array.
std::string SerializeFullProfileToJson(const FSledFullProfile& Profile,
                                       const std::vector<FTricksitLandmarkDef>* OptionalWorldLandmarks = nullptr);

// Deserializes v1..v10 full profile JSON, v1 tricks.json (SchemaVersion 1 + GrabTricks/GrindTricks/FlipTricks),
// or v1 tuning-only config.json. Unspecified sections keep defaults (or SeedProfile values if provided).
FSledProfileParseResult DeserializeFullProfileFromJson(const std::string& JsonText,
                                                       const FSledFullProfile* SeedProfile = nullptr);

// Serializes end-user UI, keybind, and local audio preferences without overwriting baked physics tuning.
std::string SerializeUserSettingsToJson(const FSledHudStyleConfig& Hud, const FSledKeybindConfig& Keybinds,
                                        const FSledTuningConfig& AudioOnlyTuning);

// Deserializes user_settings.json into InOutHud, InOutKeybinds, and ONLY the 5 audio fields on InOutAudioOnlyTuning.
bool DeserializeUserSettingsFromJson(const std::string& JsonText, FSledHudStyleConfig& InOutHud,
                                     FSledKeybindConfig& InOutKeybinds, FSledTuningConfig& InOutAudioOnlyTuning,
                                     std::string& OutError);

} // namespace CupSled::Core
