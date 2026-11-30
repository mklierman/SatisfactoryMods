// Contract:
// Owns: Versioned FSledTuningConfig JSON serialization, strict deserialization, named presets, and runtime parameter reflection.
// Inputs: FSledTuningConfig structs, UTF-8 JSON strings, preset names ("default", "chill", "hyper"), and parameter name/value pairs.
// Outputs: Pretty JSON strings, validated FSledConfigParseResult, or error strings.
// Invariants: Always enforces SchemaVersion == 1 and ClampAndSanitize(); skips unknown keys cleanly; never throws exceptions.
// Dependencies: Core/SledTypes.h and C++20 stdlib (<string>, <vector>).

#pragma once

#include "Core/SledTypes.h"
#include <string>
#include <vector>

namespace CupSled::Core
{

struct FSledConfigParseResult
{
	bool bOk = false;
	FSledTuningConfig Config{};
	std::string Error{};
};

std::string SerializeConfigToJson(const FSledTuningConfig& Config);
FSledConfigParseResult DeserializeConfigFromJson(const std::string& JsonText);

bool ApplyPreset(const std::string& PresetName, FSledTuningConfig& InOutConfig);
bool SetConfigParam(FSledTuningConfig& InOutConfig, const std::string& ParamName, double Value, std::string& OutError);
std::vector<std::string> ListConfigParamNames();

} // namespace CupSled::Core
