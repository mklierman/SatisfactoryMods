// Contract:
// Owns: Pure ISO C++20 configurable UE FKey name bindings for FactoryCartSledding driving, tricks, camera, and editor.
// Inputs: Default constructor or JSON deserialization.
// Outputs: Validated key name strings (sanitized against empty input).
// Invariants: Zero UE/Win headers; key strings align with UE EKeys::* FName strings (e.g. "SpaceBar", "LeftMouseButton").
// Dependencies: <string>.

#pragma once

#include <string>

namespace CupSled::Core
{

struct FSledKeybindConfig
{
	std::string ThrottleFwd = "W";
	std::string BrakeBack = "S";
	std::string SteerLeft = "A";
	std::string SteerRight = "D";
	std::string AirYawLeft = "A";
	std::string AirYawRight = "D";
	std::string Ollie = "SpaceBar";
	std::string BarrelRoll = "F";
	std::string FlipTrickModifier = "LeftMouseButton";
	std::string GrabModifier = "RightMouseButton";
	std::string GrindReady = "LeftControl";
	std::string LeanForward = "LeftShift";
	std::string CameraOrbit = "MiddleMouseButton";
	std::string ToggleEditor = "F7";
	std::string ToggleControlsHints = "F6";
	std::string QuickMountSled = "E";
	std::string QuickRespawn = "R";
	std::string ToggleGrindTag = "Z";
	std::string ToggleVertTag = "G";

	void SanitizeDefaults()
	{
		auto San = [](std::string& Key, const char* Fallback)
		{
			if (Key.empty())
			{
				Key = Fallback;
			}
		};
		San(ThrottleFwd, "W");
		San(BrakeBack, "S");
		San(SteerLeft, "A");
		San(SteerRight, "D");
		San(AirYawLeft, "A");
		San(AirYawRight, "D");
		San(Ollie, "SpaceBar");
		San(BarrelRoll, "F");
		San(FlipTrickModifier, "LeftMouseButton");
		San(GrabModifier, "RightMouseButton");
		San(GrindReady, "LeftControl");
		San(LeanForward, "LeftShift");
		San(CameraOrbit, "MiddleMouseButton");
		San(ToggleEditor, "F7");
		San(ToggleControlsHints, "F6");
		San(QuickMountSled, "E");
		San(QuickRespawn, "R");
		San(ToggleGrindTag, "Z");
		San(ToggleVertTag, "G");
	}
};

} // namespace CupSled::Core
