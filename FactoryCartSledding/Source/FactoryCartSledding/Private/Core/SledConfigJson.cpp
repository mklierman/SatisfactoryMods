#include "Core/SledConfigJson.h"

#include <cctype>
#include <cmath>
#include <cstdlib>
#include <iomanip>
#include <sstream>
#include <unordered_map>

namespace CupSled::Core
{

namespace
{

enum class EFieldKind
{
	Double,
	Bool
};

struct FFieldDesc
{
	const char* Name;
	EFieldKind Kind;
	double FSledTuningConfig::* DblMember;
	bool FSledTuningConfig::* BoolMember;
};

#define SLED_DBL(Field) {#Field, EFieldKind::Double, &FSledTuningConfig::Field, nullptr}
#define SLED_BOOL(Field) {#Field, EFieldKind::Bool, nullptr, &FSledTuningConfig::Field}

const FFieldDesc kConfigFields[] = {
    SLED_DBL(MaxSpeedCmPerSec),
    SLED_DBL(GlideFrictionCoeff),
    SLED_DBL(AeroDragCoeff),
    SLED_DBL(TuckDragScale),
    SLED_DBL(DownhillSlopeBoost),
    SLED_DBL(FlatPushAccelCmPerSec2),
    SLED_DBL(FlatPushMaxSpeedCmPerSec),
    SLED_DBL(EdgeBrakeDecelCmPerSec2),
    SLED_DBL(ReverseAccelCmPerSec2),
    SLED_DBL(ReverseMaxSpeedCmPerSec),
    SLED_DBL(UnoccupiedParkDrag),

    SLED_DBL(EdgeRiseRate),
    SLED_DBL(EdgeFallRate),
    SLED_DBL(CarveLateralGripPeakCmPerSec2),
    SLED_DBL(CarveSlipPeakRad),
    SLED_DBL(DriftResidualRatio),
    SLED_DBL(CarveVelocityRedirectRate),
    SLED_DBL(CarveYawRateRadPerSec),
    SLED_DBL(YawVelocityDamping),
    SLED_DBL(VelocityAlignTorque),
    SLED_DBL(VisualCarveBankMaxDeg),
    SLED_DBL(BladeDragScale),
    SLED_DBL(BladeSlopeBoostBonus),
    SLED_DBL(BladeVisualBankMaxDeg),
    SLED_DBL(BladeEdgeMinThreshold),
    SLED_DBL(BladeSustainSec),
    SLED_DBL(BladeCarveTurnBonus),

    SLED_DBL(RestHeightCm),
    SLED_DBL(ProbeLengthCm),
    SLED_DBL(ProbeSphereRadiusCm),
    SLED_DBL(SpringStiffness),
    SLED_DBL(SpringDamping),
    SLED_DBL(BumpStopThreshold),
    SLED_DBL(BumpStopMultiplier),
    SLED_DBL(NoseRockerBoost),
    SLED_DBL(GroundAttitudeStiffness),
    SLED_DBL(GroundAttitudeDamping),
    SLED_DBL(MaxDriveableSlopeCos),
    SLED_DBL(GroundStickiness),
    SLED_BOOL(bEnableVertRampSnap),
    SLED_DBL(VertRampSnapStrength),
    SLED_DBL(LeanPumpStrength),
    SLED_DBL(LeanAirStompAccelCmPerSec2),
    SLED_DBL(LeanSlopeBoostBonus),

    SLED_DBL(OllieUpVelCmPerSec),
    SLED_DBL(OllieCooldownSec),
    SLED_DBL(AirDebounceSec),
    SLED_DBL(CoyoteTimeSec),
    SLED_DBL(AirPitchAccelRad),
    SLED_DBL(AirRollAccelRad),
    SLED_DBL(AirYawAccelRad),
    SLED_DBL(AirMaxAngSpeedRad),
    SLED_DBL(AirReleaseDamping),
    SLED_DBL(AirAutoLevelStiffness),
    SLED_DBL(AirAutoLevelDamping),
    SLED_DBL(SelfRightUpVelCmPerSec),
    SLED_DBL(SelfRightTorqueAccel),
    SLED_DBL(TrickMinCommitSec),
    SLED_DBL(TrickSwapCooldownSec),
    SLED_DBL(TrickPoseBlendInSec),
    SLED_DBL(SwitchTrickBonusMultiplier),
    SLED_BOOL(bCarrySledVisualOnFoot),
    SLED_BOOL(bEnableFlipCatchMechanic),
    SLED_DBL(FlipCatchToleranceDeg),

    SLED_DBL(CameraArmLengthCm),
    SLED_DBL(CameraPivotHeightCm),
    SLED_DBL(CameraDefaultPitchDeg),
    SLED_DBL(CameraFollowYawTauSec),
    SLED_DBL(CameraFollowPitchTauSec),
    SLED_DBL(CameraPosLagTauSec),
    SLED_DBL(CameraMinVelTrackSpeedCmPerSec),
    SLED_DBL(CameraFullVelTrackSpeedCmPerSec),
    SLED_BOOL(bCameraAutoRecenter),
    SLED_DBL(CameraFreeLookRecenterDelaySec),
    SLED_DBL(CameraFreeLookRecenterTauSec),
    SLED_DBL(CameraFreeLookPitchMinDeg),
    SLED_DBL(CameraFreeLookPitchMaxDeg),
    SLED_DBL(CameraBaseFovDeg),
    SLED_DBL(CameraMaxFovBonusDeg),
    SLED_DBL(CameraFovMaxSpeedCmPerSec),
    SLED_DBL(CameraAirTrickReacquireTauSec),

    SLED_BOOL(bEnableGrindTestMode),
    SLED_DBL(GrindCaptureRadiusCm),
    SLED_DBL(GrindHeightOffsetCm),
    SLED_DBL(RailroadGrindClearanceCm),
    SLED_DBL(GrindMinEntrySpeedCmPerSec),
    SLED_DBL(GrindStallSpeedCmPerSec),
    SLED_DBL(GrindFrictionDecelCmPerSec2),
    SLED_DBL(GrindFlatFrictionDecelCmPerSec2),
    SLED_DBL(GrindDownhillBoost),
    SLED_DBL(GrindOllieUpVelCmPerSec),
    SLED_DBL(GrindOllieSideVelCmPerSec),
    SLED_DBL(GrindReleaseHopUpVelCmPerSec),
    SLED_DBL(GrindReenterCooldownSec),
    SLED_DBL(GrindPositionStiffness),
    SLED_DBL(GrindLeanMaxDeg),
    SLED_BOOL(bEnableGrindBalanceMeter),
    SLED_DBL(GrindBalanceDifficulty),
    SLED_BOOL(bShowGrindTagOutlines),
    SLED_DBL(WipeoutDurationSec),
    SLED_DBL(ComboGraceSec),
    SLED_BOOL(bEnableTrickAudio),
    SLED_DBL(SfxVolume),
    SLED_BOOL(bEnableLandingSfx),
    SLED_BOOL(bEnableWipeoutSfx),
    SLED_BOOL(bEnableGrindSfx),
};

#undef SLED_DBL
#undef SLED_BOOL

double ReadDouble(const FSledTuningConfig& Cfg, const FFieldDesc& F)
{
	return Cfg.*(F.DblMember);
}

void WriteDouble(FSledTuningConfig& Cfg, const FFieldDesc& F, double Val)
{
	Cfg.*(F.DblMember) = Val;
}

bool ReadBool(const FSledTuningConfig& Cfg, const FFieldDesc& F)
{
	return Cfg.*(F.BoolMember);
}

void WriteBool(FSledTuningConfig& Cfg, const FFieldDesc& F, bool Val)
{
	Cfg.*(F.BoolMember) = Val;
}

std::string ToLowerAscii(std::string S)
{
	for (char& C : S)
	{
		C = static_cast<char>(std::tolower(static_cast<unsigned char>(C)));
	}
	return S;
}

struct FJsonVal
{
	enum class EKind
	{
		Null,
		Bool,
		Number,
		String,
		Array,
		Object
	};
	EKind Kind = EKind::Null;
	bool BoolVal = false;
	double NumVal = 0.0;
	std::string StrVal{};
	std::vector<FJsonVal> ArrVal{};
	std::unordered_map<std::string, FJsonVal> ObjVal{};
};

class FJsonParser
{
  public:
	explicit FJsonParser(const std::string& InSrc) : Src(InSrc)
	{
	}

	bool ParseRoot(FJsonVal& OutVal, std::string& OutErr)
	{
		SkipWs();
		if (!ParseValue(OutVal, OutErr, 0))
		{
			return false;
		}
		SkipWs();
		if (Pos != Src.size())
		{
			OutErr = "Unexpected trailing characters in JSON.";
			return false;
		}
		return true;
	}

  private:
	const std::string& Src;
	size_t Pos = 0;

	void SkipWs()
	{
		while (Pos < Src.size() && std::isspace(static_cast<unsigned char>(Src[Pos])))
		{
			++Pos;
		}
	}

	bool Consume(char Expected)
	{
		if (Pos < Src.size() && Src[Pos] == Expected)
		{
			++Pos;
			return true;
		}
		return false;
	}

	bool ParseValue(FJsonVal& Out, std::string& OutErr, int Depth)
	{
		if (Depth > 32)
		{
			OutErr = "JSON nesting depth exceeded.";
			return false;
		}
		SkipWs();
		if (Pos >= Src.size())
		{
			OutErr = "Unexpected end of JSON input.";
			return false;
		}
		const char Ch = Src[Pos];
		if (Ch == '{')
		{
			return ParseObject(Out, OutErr, Depth + 1);
		}
		if (Ch == '[')
		{
			return ParseArray(Out, OutErr, Depth + 1);
		}
		if (Ch == '"')
		{
			Out.Kind = FJsonVal::EKind::String;
			return ParseString(Out.StrVal, OutErr);
		}
		if (Ch == 't' && Src.compare(Pos, 4, "true") == 0)
		{
			Pos += 4;
			Out.Kind = FJsonVal::EKind::Bool;
			Out.BoolVal = true;
			return true;
		}
		if (Ch == 'f' && Src.compare(Pos, 5, "false") == 0)
		{
			Pos += 5;
			Out.Kind = FJsonVal::EKind::Bool;
			Out.BoolVal = false;
			return true;
		}
		if (Ch == 'n' && Src.compare(Pos, 4, "null") == 0)
		{
			Pos += 4;
			Out.Kind = FJsonVal::EKind::Null;
			return true;
		}
		if (Ch == '-' || std::isdigit(static_cast<unsigned char>(Ch)))
		{
			return ParseNumber(Out, OutErr);
		}
		OutErr = "Invalid JSON token.";
		return false;
	}

	bool ParseString(std::string& OutStr, std::string& OutErr)
	{
		if (!Consume('"'))
		{
			OutErr = "Expected opening quote.";
			return false;
		}
		OutStr.clear();
		while (Pos < Src.size())
		{
			const char Ch = Src[Pos++];
			if (Ch == '"')
			{
				return true;
			}
			if (Ch == '\\')
			{
				if (Pos >= Src.size())
				{
					OutErr = "Unterminated string escape.";
					return false;
				}
				const char Esc = Src[Pos++];
				switch (Esc)
				{
				case '"':
					OutStr.push_back('"');
					break;
				case '\\':
					OutStr.push_back('\\');
					break;
				case '/':
					OutStr.push_back('/');
					break;
				case 'b':
					OutStr.push_back('\b');
					break;
				case 'f':
					OutStr.push_back('\f');
					break;
				case 'n':
					OutStr.push_back('\n');
					break;
				case 'r':
					OutStr.push_back('\r');
					break;
				case 't':
					OutStr.push_back('\t');
					break;
				default:
					OutStr.push_back(Esc);
					break;
				}
			}
			else
			{
				OutStr.push_back(Ch);
			}
		}
		OutErr = "Unterminated JSON string.";
		return false;
	}

	bool ParseNumber(FJsonVal& Out, std::string& OutErr)
	{
		const size_t Start = Pos;
		if (Src[Pos] == '-')
		{
			++Pos;
		}
		while (Pos < Src.size() && std::isdigit(static_cast<unsigned char>(Src[Pos])))
		{
			++Pos;
		}
		if (Pos < Src.size() && Src[Pos] == '.')
		{
			++Pos;
			while (Pos < Src.size() && std::isdigit(static_cast<unsigned char>(Src[Pos])))
			{
				++Pos;
			}
		}
		if (Pos < Src.size() && (Src[Pos] == 'e' || Src[Pos] == 'E'))
		{
			++Pos;
			if (Pos < Src.size() && (Src[Pos] == '+' || Src[Pos] == '-'))
			{
				++Pos;
			}
			while (Pos < Src.size() && std::isdigit(static_cast<unsigned char>(Src[Pos])))
			{
				++Pos;
			}
		}
		const std::string Token = Src.substr(Start, Pos - Start);
		char* EndPtr = nullptr;
		const double Val = std::strtod(Token.c_str(), &EndPtr);
		if (EndPtr == Token.c_str() || !std::isfinite(Val))
		{
			OutErr = "Invalid numeric literal.";
			return false;
		}
		Out.Kind = FJsonVal::EKind::Number;
		Out.NumVal = Val;
		return true;
	}

	bool ParseArray(FJsonVal& Out, std::string& OutErr, int Depth)
	{
		if (!Consume('['))
		{
			return false;
		}
		Out.Kind = FJsonVal::EKind::Array;
		SkipWs();
		if (Consume(']'))
		{
			return true;
		}
		while (true)
		{
			FJsonVal Elem;
			if (!ParseValue(Elem, OutErr, Depth))
			{
				return false;
			}
			Out.ArrVal.push_back(std::move(Elem));
			SkipWs();
			if (Consume(']'))
			{
				return true;
			}
			if (!Consume(','))
			{
				OutErr = "Expected ',' or ']' in array.";
				return false;
			}
		}
	}

	bool ParseObject(FJsonVal& Out, std::string& OutErr, int Depth)
	{
		if (!Consume('{'))
		{
			return false;
		}
		Out.Kind = FJsonVal::EKind::Object;
		SkipWs();
		if (Consume('}'))
		{
			return true;
		}
		while (true)
		{
			SkipWs();
			std::string Key;
			if (!ParseString(Key, OutErr))
			{
				return false;
			}
			SkipWs();
			if (!Consume(':'))
			{
				OutErr = "Expected ':' after object key.";
				return false;
			}
			FJsonVal Val;
			if (!ParseValue(Val, OutErr, Depth))
			{
				return false;
			}
			Out.ObjVal[std::move(Key)] = std::move(Val);
			SkipWs();
			if (Consume('}'))
			{
				return true;
			}
			if (!Consume(','))
			{
				OutErr = "Expected ',' or '}' in object.";
				return false;
			}
		}
	}
};

} // namespace

std::string SerializeConfigToJson(const FSledTuningConfig& RawConfig)
{
	FSledTuningConfig Config = RawConfig;
	Config.ClampAndSanitize();

	std::ostringstream Out;
	Out << std::setprecision(9);
	Out << "{\n";
	Out << "  \"SchemaVersion\": " << Config.SchemaVersion;
	for (const FFieldDesc& F : kConfigFields)
	{
		Out << ",\n  \"" << F.Name << "\": ";
		if (F.Kind == EFieldKind::Bool)
		{
			Out << (ReadBool(Config, F) ? "true" : "false");
		}
		else
		{
			Out << ReadDouble(Config, F);
		}
	}
	Out << "\n}\n";
	return Out.str();
}

FSledConfigParseResult DeserializeConfigFromJson(const std::string& JsonText)
{
	FSledConfigParseResult Res;
	FJsonParser Parser(JsonText);
	FJsonVal Root;
	if (!Parser.ParseRoot(Root, Res.Error))
	{
		return Res;
	}
	if (Root.Kind != FJsonVal::EKind::Object)
	{
		Res.Error = "Root JSON value must be an object.";
		return Res;
	}

	const auto VerIt = Root.ObjVal.find("SchemaVersion");
	if (VerIt != Root.ObjVal.end())
	{
		if (VerIt->second.Kind != FJsonVal::EKind::Number || static_cast<int32_t>(VerIt->second.NumVal) != 1)
		{
			Res.Error = "Unsupported SchemaVersion (expected 1).";
			return Res;
		}
	}

	FSledTuningConfig Config;
	for (const FFieldDesc& F : kConfigFields)
	{
		const auto It = Root.ObjVal.find(F.Name);
		if (It == Root.ObjVal.end())
		{
			continue;
		}
		if (F.Kind == EFieldKind::Bool)
		{
			if (It->second.Kind == FJsonVal::EKind::Bool)
			{
				WriteBool(Config, F, It->second.BoolVal);
			}
			else if (It->second.Kind == FJsonVal::EKind::Number)
			{
				WriteBool(Config, F, It->second.NumVal != 0.0);
			}
		}
		else if (It->second.Kind == FJsonVal::EKind::Number)
		{
			WriteDouble(Config, F, It->second.NumVal);
		}
	}

	Config.ClampAndSanitize();
	Res.bOk = true;
	Res.Config = Config;
	return Res;
}

bool ApplyPreset(const std::string& PresetName, FSledTuningConfig& InOutConfig)
{
	const std::string Key = ToLowerAscii(PresetName);
	const bool bKeepGrind = InOutConfig.bEnableGrindTestMode;

	if (Key == "default" || Key == "race")
	{
		InOutConfig = FSledTuningConfig{};
		InOutConfig.bEnableGrindTestMode = bKeepGrind;
		InOutConfig.ClampAndSanitize();
		return true;
	}
	if (Key == "chill" || Key == "powder")
	{
		InOutConfig = FSledTuningConfig{};
		InOutConfig.MaxSpeedCmPerSec = 5800.0;
		InOutConfig.DownhillSlopeBoost = 1.35;
		InOutConfig.AeroDragCoeff = 0.000036;
		InOutConfig.BladeSlopeBoostBonus = 0.35;
		InOutConfig.CarveYawRateRadPerSec = 2.0;
		InOutConfig.AirPitchAccelRad = 10.5;
		InOutConfig.AirRollAccelRad = 12.0;
		InOutConfig.AirYawAccelRad = 9.5;
		InOutConfig.AirMaxAngSpeedRad = 4.6;
		InOutConfig.bEnableGrindTestMode = bKeepGrind;
		InOutConfig.ClampAndSanitize();
		return true;
	}
	if (Key == "hyper" || Key == "chaos" || Key == "turbo")
	{
		InOutConfig = FSledTuningConfig{};
		InOutConfig.MaxSpeedCmPerSec = 12500.0;
		InOutConfig.DownhillSlopeBoost = 2.45;
		InOutConfig.AeroDragCoeff = 0.000016;
		InOutConfig.BladeSlopeBoostBonus = 0.85;
		InOutConfig.FlatPushAccelCmPerSec2 = 1600.0;
		InOutConfig.FlatPushMaxSpeedCmPerSec = 3400.0;
		InOutConfig.OllieUpVelCmPerSec = 820.0;
		InOutConfig.AirPitchAccelRad = 19.0;
		InOutConfig.AirRollAccelRad = 21.0;
		InOutConfig.AirYawAccelRad = 16.0;
		InOutConfig.AirMaxAngSpeedRad = 8.0;
		InOutConfig.bEnableGrindTestMode = bKeepGrind;
		InOutConfig.ClampAndSanitize();
		return true;
	}
	return false;
}

bool SetConfigParam(FSledTuningConfig& InOutConfig, const std::string& ParamName, double Value, std::string& OutError)
{
	if (!std::isfinite(Value))
	{
		OutError = "Parameter value must be finite.";
		return false;
	}
	const std::string TargetLower = ToLowerAscii(ParamName);
	for (const FFieldDesc& F : kConfigFields)
	{
		if (ToLowerAscii(F.Name) == TargetLower)
		{
			if (F.Kind == EFieldKind::Bool)
			{
				WriteBool(InOutConfig, F, Value != 0.0);
			}
			else
			{
				WriteDouble(InOutConfig, F, Value);
			}
			InOutConfig.ClampAndSanitize();
			return true;
		}
	}
	OutError = "Unknown tuning parameter: " + ParamName;
	return false;
}

std::vector<std::string> ListConfigParamNames()
{
	std::vector<std::string> Names;
	Names.reserve(sizeof(kConfigFields) / sizeof(kConfigFields[0]));
	for (const FFieldDesc& F : kConfigFields)
	{
		Names.emplace_back(F.Name);
	}
	return Names;
}

} // namespace CupSled::Core
