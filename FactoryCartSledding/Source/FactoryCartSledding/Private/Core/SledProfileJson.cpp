#include "Core/SledProfileJson.h"
#include "Core/SledConfigJson.h"

#include <algorithm>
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

std::string EscapeJson(const std::string& In)
{
	std::string Out;
	Out.reserve(In.size() + 8);
	for (const char Ch : In)
	{
		switch (Ch)
		{
		case '"':
			Out += "\\\"";
			break;
		case '\\':
			Out += "\\\\";
			break;
		case '\b':
			Out += "\\b";
			break;
		case '\f':
			Out += "\\f";
			break;
		case '\n':
			Out += "\\n";
			break;
		case '\r':
			Out += "\\r";
			break;
		case '\t':
			Out += "\\t";
			break;
		default:
			if (static_cast<unsigned char>(Ch) < 0x20)
			{
				char Buf[8];
				std::snprintf(Buf, sizeof(Buf), "\\u%04x", static_cast<unsigned int>(static_cast<unsigned char>(Ch)));
				Out += Buf;
			}
			else
			{
				Out.push_back(Ch);
			}
			break;
		}
	}
	return Out;
}

void AppendVec3Json(std::ostringstream& Out, const DVec3& V)
{
	Out << "[" << V.X << ", " << V.Y << ", " << V.Z << "]";
}

const char* ConditionToString(ETricksitCondition Cond)
{
	switch (Cond)
	{
	case ETricksitCondition::AnyTrick:
		return "AnyTrick";
	case ETricksitCondition::AnyGrind:
		return "AnyGrind";
	case ETricksitCondition::GrindPipe:
		return "GrindPipe";
	case ETricksitCondition::GrindBeam:
		return "GrindBeam";
	case ETricksitCondition::JumpGap:
		return "JumpGap";
	case ETricksitCondition::AirFlipOrGrab:
		return "AirFlipOrGrab";
	default:
		return "AnyTrick";
	}
}

const char* GapRoleToString(ETricksitGapRole Role)
{
	switch (Role)
	{
	case ETricksitGapRole::Single:
		return "Single";
	case ETricksitGapRole::GapStartA:
		return "GapStartA";
	case ETricksitGapRole::GapEndB:
		return "GapEndB";
	default:
		return "Single";
	}
}

std::string IndentJsonBlock(const std::string& JsonText, const std::string& Prefix)
{
	std::string Trimmed = JsonText;
	while (!Trimmed.empty() && (Trimmed.back() == '\n' || Trimmed.back() == '\r' || Trimmed.back() == ' '))
	{
		Trimmed.pop_back();
	}
	std::string Out;
	Out.reserve(Trimmed.size() + 128);
	for (size_t i = 0; i < Trimmed.size(); ++i)
	{
		Out.push_back(Trimmed[i]);
		if (Trimmed[i] == '\n' && i + 1 < Trimmed.size())
		{
			Out += Prefix;
		}
	}
	return Out;
}

struct FPJsonVal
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
	std::string StrVal;
	std::vector<FPJsonVal> ArrVal;
	std::unordered_map<std::string, FPJsonVal> ObjVal;
	size_t RawStart = 0;
	size_t RawEnd = 0;
};

class FProfileJsonParser
{
  public:
	explicit FProfileJsonParser(const std::string& InSrc) : Src(InSrc)
	{
	}

	bool ParseRoot(FPJsonVal& Out, std::string& OutErr)
	{
		SkipWs();
		if (!ParseValue(Out, OutErr, 0))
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

	bool ParseValue(FPJsonVal& Out, std::string& OutErr, int Depth)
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
		Out.RawStart = Pos;
		const char Ch = Src[Pos];
		bool bOk = false;
		if (Ch == '{')
		{
			bOk = ParseObject(Out, OutErr, Depth + 1);
		}
		else if (Ch == '[')
		{
			bOk = ParseArray(Out, OutErr, Depth + 1);
		}
		else if (Ch == '"')
		{
			Out.Kind = FPJsonVal::EKind::String;
			bOk = ParseString(Out.StrVal, OutErr);
		}
		else if (Ch == 't' && Src.compare(Pos, 4, "true") == 0)
		{
			Pos += 4;
			Out.Kind = FPJsonVal::EKind::Bool;
			Out.BoolVal = true;
			bOk = true;
		}
		else if (Ch == 'f' && Src.compare(Pos, 5, "false") == 0)
		{
			Pos += 5;
			Out.Kind = FPJsonVal::EKind::Bool;
			Out.BoolVal = false;
			bOk = true;
		}
		else if (Ch == 'n' && Src.compare(Pos, 4, "null") == 0)
		{
			Pos += 4;
			Out.Kind = FPJsonVal::EKind::Null;
			bOk = true;
		}
		else if (Ch == '-' || std::isdigit(static_cast<unsigned char>(Ch)))
		{
			bOk = ParseNumber(Out, OutErr);
		}
		else
		{
			OutErr = "Invalid JSON token.";
			return false;
		}
		Out.RawEnd = Pos;
		return bOk;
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

	bool ParseNumber(FPJsonVal& Out, std::string& OutErr)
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
		Out.Kind = FPJsonVal::EKind::Number;
		Out.NumVal = Val;
		return true;
	}

	bool ParseArray(FPJsonVal& Out, std::string& OutErr, int Depth)
	{
		if (!Consume('['))
		{
			return false;
		}
		Out.Kind = FPJsonVal::EKind::Array;
		SkipWs();
		if (Consume(']'))
		{
			return true;
		}
		while (true)
		{
			FPJsonVal Elem;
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

	bool ParseObject(FPJsonVal& Out, std::string& OutErr, int Depth)
	{
		if (!Consume('{'))
		{
			return false;
		}
		Out.Kind = FPJsonVal::EKind::Object;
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
			FPJsonVal Val;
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

double ClampFinite(double Val, double Lo, double Hi)
{
	if (!std::isfinite(Val))
	{
		return 0.0;
	}
	return std::clamp(Val, Lo, Hi);
}

void ParseVec3Array(const FPJsonVal& Obj, const char* Key, DVec3& InOutVec, double Lo, double Hi)
{
	const auto It = Obj.ObjVal.find(Key);
	if (It == Obj.ObjVal.end() || It->second.Kind != FPJsonVal::EKind::Array || It->second.ArrVal.size() < 3)
	{
		return;
	}
	const auto& A = It->second.ArrVal;
	if (A[0].Kind == FPJsonVal::EKind::Number)
	{
		InOutVec.X = ClampFinite(A[0].NumVal, Lo, Hi);
	}
	if (A[1].Kind == FPJsonVal::EKind::Number)
	{
		InOutVec.Y = ClampFinite(A[1].NumVal, Lo, Hi);
	}
	if (A[2].Kind == FPJsonVal::EKind::Number)
	{
		InOutVec.Z = ClampFinite(A[2].NumVal, Lo, Hi);
	}
}

void ParseVisualFields(const FPJsonVal& Obj, FTrickVisualSpec& InOutVisual)
{
	const auto PoseIt = Obj.ObjVal.find("Pose");
	if (PoseIt != Obj.ObjVal.end() && PoseIt->second.Kind == FPJsonVal::EKind::String)
	{
		EPioneerPoseId ParsedPose = InOutVisual.Pose;
		if (ParsePoseId(PoseIt->second.StrVal, ParsedPose))
		{
			InOutVisual.Pose = ParsedPose;
		}
	}
	ParseVec3Array(Obj, "PioneerOffset", InOutVisual.PioneerOffsetCm, -300.0, 300.0);
	ParseVec3Array(Obj, "PioneerRot", InOutVisual.PioneerRotDeg, -180.0, 180.0);
	ParseVec3Array(Obj, "SledOffset", InOutVisual.SledOffsetCm, -300.0, 300.0);
	ParseVec3Array(Obj, "SledRot", InOutVisual.SledRotDeg, -180.0, 180.0);
}

bool ParseKeybindField(const FPJsonVal& Obj, const char* Field, std::string& OutKey)
{
	const auto It = Obj.ObjVal.find(Field);
	if (It != Obj.ObjVal.end() && It->second.Kind == FPJsonVal::EKind::String && !It->second.StrVal.empty())
	{
		OutKey = It->second.StrVal;
		return true;
	}
	return false;
}

void ParseStringField(const FPJsonVal& Obj, const char* Field, std::string& OutStr)
{
	const auto It = Obj.ObjVal.find(Field);
	if (It != Obj.ObjVal.end() && It->second.Kind == FPJsonVal::EKind::String)
	{
		OutStr = It->second.StrVal;
	}
}

void ParseDoubleField(const FPJsonVal& Obj, const char* Field, double& OutVal, double Lo, double Hi)
{
	const auto It = Obj.ObjVal.find(Field);
	if (It != Obj.ObjVal.end() && It->second.Kind == FPJsonVal::EKind::Number && std::isfinite(It->second.NumVal))
	{
		OutVal = std::clamp(It->second.NumVal, Lo, Hi);
	}
}

int32_t ClampDoubleToInt32(double Val, int32_t Lo, int32_t Hi)
{
	if (!std::isfinite(Val))
	{
		return Lo;
	}
	const double Clamped = std::clamp(Val, static_cast<double>(Lo), static_cast<double>(Hi));
	return std::clamp(static_cast<int32_t>(std::llround(Clamped)), Lo, Hi);
}

void ParseIntField(const FPJsonVal& Obj, const char* Field, int32_t& OutVal, int32_t Lo, int32_t Hi)
{
	const auto It = Obj.ObjVal.find(Field);
	if (It != Obj.ObjVal.end() && It->second.Kind == FPJsonVal::EKind::Number && std::isfinite(It->second.NumVal))
	{
		OutVal = ClampDoubleToInt32(It->second.NumVal, Lo, Hi);
	}
}

void ParseBoolField(const FPJsonVal& Obj, const char* Field, bool& OutVal)
{
	const auto It = Obj.ObjVal.find(Field);
	if (It != Obj.ObjVal.end())
	{
		if (It->second.Kind == FPJsonVal::EKind::Bool)
		{
			OutVal = It->second.BoolVal;
		}
		else if (It->second.Kind == FPJsonVal::EKind::Number && std::isfinite(It->second.NumVal))
		{
			OutVal = (It->second.NumVal != 0.0);
		}
	}
}

bool ApproxVec3(const DVec3& A, const DVec3& B)
{
	return std::fabs(A.X - B.X) < 1e-4 && std::fabs(A.Y - B.Y) < 1e-4 && std::fabs(A.Z - B.Z) < 1e-4;
}

DVec3 LegacyV4CartFlipSpinRate(uint8_t Id)
{
	switch (Id)
	{
	case 42:
		return {-760.0, 0.0, 0.0};
	case 43:
		return {-680.0, 680.0, 680.0};
	case 44:
		return {0.0, 0.0, 780.0};
	case 45:
		return {0.0, 760.0, 760.0};
	case 46:
		return {0.0, 640.0, 0.0};
	case 47:
		return {680.0, -680.0, -680.0};
	case 48:
		return {0.0, 0.0, -780.0};
	case 49:
		return {0.0, -640.0, 0.0};
	default:
		return {};
	}
}

DVec3 LegacyV6CartFlipSpinRate(uint8_t Id)
{
	switch (Id)
	{
	case 42:
		return {-490.0, 0.0, 0.0};
	case 43:
		return {-470.0, 470.0, 470.0};
	case 44:
		return {0.0, 0.0, 500.0};
	case 45:
		return {0.0, 490.0, 490.0};
	case 46:
		return {0.0, 450.0, 0.0};
	case 47:
		return {470.0, -470.0, -470.0};
	case 48:
		return {0.0, 0.0, -500.0};
	case 49:
		return {0.0, -450.0, 0.0};
	default:
		return {};
	}
}

void AppendKeybindsJson(std::ostringstream& Out, const FSledKeybindConfig& Keybinds)
{
	Out << "  \"Keybinds\": {\n";
	Out << "    \"ThrottleFwd\": \"" << EscapeJson(Keybinds.ThrottleFwd) << "\",\n";
	Out << "    \"BrakeBack\": \"" << EscapeJson(Keybinds.BrakeBack) << "\",\n";
	Out << "    \"SteerLeft\": \"" << EscapeJson(Keybinds.SteerLeft) << "\",\n";
	Out << "    \"SteerRight\": \"" << EscapeJson(Keybinds.SteerRight) << "\",\n";
	Out << "    \"AirYawLeft\": \"" << EscapeJson(Keybinds.AirYawLeft) << "\",\n";
	Out << "    \"AirYawRight\": \"" << EscapeJson(Keybinds.AirYawRight) << "\",\n";
	Out << "    \"Ollie\": \"" << EscapeJson(Keybinds.Ollie) << "\",\n";
	Out << "    \"BarrelRoll\": \"" << EscapeJson(Keybinds.BarrelRoll) << "\",\n";
	Out << "    \"FlipTrickModifier\": \"" << EscapeJson(Keybinds.FlipTrickModifier) << "\",\n";
	Out << "    \"GrindReady\": \"" << EscapeJson(Keybinds.GrindReady) << "\",\n";
	Out << "    \"GrabModifier\": \"" << EscapeJson(Keybinds.GrabModifier) << "\",\n";
	Out << "    \"LeanForward\": \"" << EscapeJson(Keybinds.LeanForward) << "\",\n";
	Out << "    \"CameraOrbit\": \"" << EscapeJson(Keybinds.CameraOrbit) << "\",\n";
	Out << "    \"ToggleEditor\": \"" << EscapeJson(Keybinds.ToggleEditor) << "\",\n";
	Out << "    \"ToggleControlsHints\": \"" << EscapeJson(Keybinds.ToggleControlsHints) << "\",\n";
	Out << "    \"QuickMountSled\": \"" << EscapeJson(Keybinds.QuickMountSled) << "\",\n";
	Out << "    \"QuickRespawn\": \"" << EscapeJson(Keybinds.QuickRespawn) << "\",\n";
	Out << "    \"ToggleGrindTag\": \"" << EscapeJson(Keybinds.ToggleGrindTag) << "\",\n";
	Out << "    \"ToggleVertTag\": \"" << EscapeJson(Keybinds.ToggleVertTag) << "\"\n";
	Out << "  }";
}

void AppendHudStyleJson(std::ostringstream& Out, const FSledHudStyleConfig& H)
{
	Out << "  \"HudStyle\": {\n";
	Out << "    \"Anchor\": \"" << GetHudAnchorName(H.Anchor) << "\",\n";
	Out << "    \"OffsetX\": " << H.OffsetX << ",\n";
	Out << "    \"OffsetY\": " << H.OffsetY << ",\n";
	Out << "    \"Scale\": " << H.Scale << ",\n";
	Out << "    \"Theme\": \"" << GetHudThemeName(H.Theme) << "\",\n";
	Out << "    \"Opacity\": " << H.Opacity << ",\n";
	Out << "    \"BackgroundAlpha\": " << H.BackgroundAlpha << ",\n";
	Out << "    \"OutlineThickness\": " << H.OutlineThickness << ",\n";
	Out << "    \"ScoreFontSize\": " << H.ScoreFontSize << ",\n";
	Out << "    \"ChainFontSize\": " << H.ChainFontSize << ",\n";
	Out << "    \"ScoreColor\": ";
	AppendVec3Json(Out, H.ScoreColorRgb);
	Out << ",\n";
	Out << "    \"ChainColor\": ";
	AppendVec3Json(Out, H.ChainColorRgb);
	Out << ",\n";
	Out << "    \"AccentColor\": ";
	AppendVec3Json(Out, H.AccentColorRgb);
	Out << ",\n";
	Out << "    \"WipeoutColor\": ";
	AppendVec3Json(Out, H.WipeoutColorRgb);
	Out << ",\n";
	Out << "    \"BackgroundColor\": ";
	AppendVec3Json(Out, H.BackgroundColorRgb);
	Out << ",\n";
	Out << "    \"bShowTrickHud\": " << (H.bShowTrickHud ? "true" : "false") << ",\n";
	Out << "    \"bShowTrickChain\": " << (H.bShowTrickChain ? "true" : "false") << ",\n";
	Out << "    \"bShowGraceBar\": " << (H.bShowGraceBar ? "true" : "false") << ",\n";
	Out << "    \"bShowLandmarkBanner\": " << (H.bShowLandmarkBanner ? "true" : "false") << ",\n";
	Out << "    \"bShowSessionScoreWhenIdle\": " << (H.bShowSessionScoreWhenIdle ? "true" : "false") << ",\n";
	Out << "    \"bShowSpeedometer\": " << (H.bShowSpeedometer ? "true" : "false") << ",\n";
	Out << "    \"bShowSwitchIndicator\": " << (H.bShowSwitchIndicator ? "true" : "false") << ",\n";
	Out << "    \"bShowControlsOverlay\": " << (H.bShowControlsOverlay ? "true" : "false") << ",\n";
	Out << "    \"bHideVanillaTooltips\": " << (H.bHideVanillaTooltips ? "true" : "false") << ",\n";
	Out << "    \"bHideVanillaVehicleHud\": " << (H.bHideVanillaVehicleHud ? "true" : "false") << ",\n";
	Out << "    \"bHideVanillaCompass\": " << (H.bHideVanillaCompass ? "true" : "false") << ",\n";
	Out << "    \"bHideVanillaCrosshair\": " << (H.bHideVanillaCrosshair ? "true" : "false") << ",\n";
	Out << "    \"bHideVanillaSideHud\": " << (H.bHideVanillaSideHud ? "true" : "false") << ",\n";
	Out << "    \"bHideAllVanillaHud\": " << (H.bHideAllVanillaHud ? "true" : "false") << "\n";
	Out << "  }";
}

void ParseKeybindsSection(const FPJsonVal& Root, int32_t InputSchemaVer, FSledKeybindConfig& Keybinds)
{
	if (const auto KbIt = Root.ObjVal.find("Keybinds");
	    KbIt != Root.ObjVal.end() && KbIt->second.Kind == FPJsonVal::EKind::Object)
	{
		const FPJsonVal& K = KbIt->second;
		ParseKeybindField(K, "ThrottleFwd", Keybinds.ThrottleFwd);
		ParseKeybindField(K, "BrakeBack", Keybinds.BrakeBack);
		ParseKeybindField(K, "SteerLeft", Keybinds.SteerLeft);
		ParseKeybindField(K, "SteerRight", Keybinds.SteerRight);
		ParseKeybindField(K, "AirYawLeft", Keybinds.AirYawLeft);
		ParseKeybindField(K, "AirYawRight", Keybinds.AirYawRight);
		ParseKeybindField(K, "Ollie", Keybinds.Ollie);
		ParseKeybindField(K, "BarrelRoll", Keybinds.BarrelRoll);
		const bool bHasFlipTrickModifier = ParseKeybindField(K, "FlipTrickModifier", Keybinds.FlipTrickModifier);
		ParseKeybindField(K, "GrindReady", Keybinds.GrindReady);
		ParseKeybindField(K, "GrabModifier", Keybinds.GrabModifier);
		const bool bHasLeanForward = ParseKeybindField(K, "LeanForward", Keybinds.LeanForward);
		ParseKeybindField(K, "CameraOrbit", Keybinds.CameraOrbit);
		ParseKeybindField(K, "ToggleEditor", Keybinds.ToggleEditor);
		ParseKeybindField(K, "ToggleControlsHints", Keybinds.ToggleControlsHints);
		ParseKeybindField(K, "QuickMountSled", Keybinds.QuickMountSled);
		ParseKeybindField(K, "QuickRespawn", Keybinds.QuickRespawn);
		ParseKeybindField(K, "ToggleGrindTag", Keybinds.ToggleGrindTag);
		const bool bHasToggleVertTag = ParseKeybindField(K, "ToggleVertTag", Keybinds.ToggleVertTag);

		if (InputSchemaVer <= 3)
		{
			if (!bHasFlipTrickModifier && Keybinds.GrabModifier == "LeftMouseButton")
			{
				Keybinds.GrabModifier = "C";
				Keybinds.FlipTrickModifier = "LeftMouseButton";
			}
			if (!bHasLeanForward && Keybinds.GrabModifier == "LeftShift")
			{
				Keybinds.GrabModifier = "C";
				Keybinds.LeanForward = "LeftShift";
			}
			if (!bHasLeanForward && Keybinds.GrindReady == "LeftShift")
			{
				Keybinds.GrindReady = "LeftControl";
				Keybinds.LeanForward = "LeftShift";
			}
		}
		if (InputSchemaVer <= 4)
		{
			if (Keybinds.GrabModifier == Keybinds.FlipTrickModifier && Keybinds.GrabModifier == "LeftMouseButton")
			{
				Keybinds.GrabModifier = "C";
			}
			if (Keybinds.GrabModifier == Keybinds.LeanForward && Keybinds.GrabModifier == "LeftShift")
			{
				Keybinds.GrabModifier = "C";
			}
			if (Keybinds.GrindReady == Keybinds.LeanForward && Keybinds.GrindReady == "LeftShift")
			{
				Keybinds.GrindReady = "LeftControl";
			}
		}
		if (InputSchemaVer <= 9)
		{
			if (Keybinds.BarrelRoll == "R")
			{
				Keybinds.BarrelRoll = "F";
			}
			if (Keybinds.QuickMountSled == "G")
			{
				Keybinds.QuickMountSled = "E";
			}
			if (Keybinds.QuickRespawn == "E" || Keybinds.QuickRespawn == "LeftAlt")
			{
				Keybinds.QuickRespawn = "R";
			}
			if (Keybinds.ToggleGrindTag == "T")
			{
				Keybinds.ToggleGrindTag = "Z";
			}
			if (!bHasToggleVertTag || Keybinds.ToggleVertTag == Keybinds.QuickMountSled)
			{
				Keybinds.ToggleVertTag = "G";
			}
		}
	}
	Keybinds.SanitizeDefaults();
}

void ParseHudStyleSection(const FPJsonVal& Root, int32_t InputSchemaVer, FSledHudStyleConfig& HudStyle)
{
	if (const auto HudIt = Root.ObjVal.find("HudStyle");
	    HudIt != Root.ObjVal.end() && HudIt->second.Kind == FPJsonVal::EKind::Object)
	{
		const FPJsonVal& HObj = HudIt->second;
		if (const auto AIt = HObj.ObjVal.find("Anchor");
		    AIt != HObj.ObjVal.end() && AIt->second.Kind == FPJsonVal::EKind::String)
		{
			ParseHudAnchor(AIt->second.StrVal, HudStyle.Anchor);
		}
		ParseDoubleField(HObj, "OffsetX", HudStyle.OffsetX, -960.0, 960.0);
		ParseDoubleField(HObj, "OffsetY", HudStyle.OffsetY, -540.0, 540.0);
		ParseDoubleField(HObj, "Scale", HudStyle.Scale, 0.5, 2.5);
		if (const auto TIt = HObj.ObjVal.find("Theme");
		    TIt != HObj.ObjVal.end() && TIt->second.Kind == FPJsonVal::EKind::String)
		{
			ParseHudTheme(TIt->second.StrVal, HudStyle.Theme);
		}
		ParseDoubleField(HObj, "Opacity", HudStyle.Opacity, 0.15, 1.0);
		ParseDoubleField(HObj, "BackgroundAlpha", HudStyle.BackgroundAlpha, 0.0, 0.95);
		ParseIntField(HObj, "OutlineThickness", HudStyle.OutlineThickness, 0, 6);
		ParseIntField(HObj, "ScoreFontSize", HudStyle.ScoreFontSize, 14, 56);
		ParseIntField(HObj, "ChainFontSize", HudStyle.ChainFontSize, 10, 36);
		ParseVec3Array(HObj, "ScoreColor", HudStyle.ScoreColorRgb, 0.0, 1.0);
		ParseVec3Array(HObj, "ChainColor", HudStyle.ChainColorRgb, 0.0, 1.0);
		ParseVec3Array(HObj, "AccentColor", HudStyle.AccentColorRgb, 0.0, 1.0);
		ParseVec3Array(HObj, "WipeoutColor", HudStyle.WipeoutColorRgb, 0.0, 1.0);
		ParseVec3Array(HObj, "BackgroundColor", HudStyle.BackgroundColorRgb, 0.0, 1.0);
		ParseBoolField(HObj, "bShowTrickHud", HudStyle.bShowTrickHud);
		ParseBoolField(HObj, "bShowTrickChain", HudStyle.bShowTrickChain);
		ParseBoolField(HObj, "bShowGraceBar", HudStyle.bShowGraceBar);
		ParseBoolField(HObj, "bShowLandmarkBanner", HudStyle.bShowLandmarkBanner);
		ParseBoolField(HObj, "bShowSessionScoreWhenIdle", HudStyle.bShowSessionScoreWhenIdle);
		ParseBoolField(HObj, "bShowSpeedometer", HudStyle.bShowSpeedometer);
		ParseBoolField(HObj, "bShowSwitchIndicator", HudStyle.bShowSwitchIndicator);
		ParseBoolField(HObj, "bShowControlsOverlay", HudStyle.bShowControlsOverlay);
		ParseBoolField(HObj, "bHideVanillaTooltips", HudStyle.bHideVanillaTooltips);
		ParseBoolField(HObj, "bHideVanillaVehicleHud", HudStyle.bHideVanillaVehicleHud);
		ParseBoolField(HObj, "bHideVanillaCompass", HudStyle.bHideVanillaCompass);
		ParseBoolField(HObj, "bHideVanillaCrosshair", HudStyle.bHideVanillaCrosshair);
		ParseBoolField(HObj, "bHideVanillaSideHud", HudStyle.bHideVanillaSideHud);
		ParseBoolField(HObj, "bHideAllVanillaHud", HudStyle.bHideAllVanillaHud);
	}
	if (InputSchemaVer <= 6)
	{
		if (!HudStyle.bHideAllVanillaHud)
		{
			HudStyle.bHideAllVanillaHud = true;
		}
		if (!HudStyle.bShowSpeedometer)
		{
			HudStyle.bShowSpeedometer = true;
		}
	}
	HudStyle.ClampAndSanitize();
}

} // namespace

std::string SerializeFullProfileToJson(const FSledFullProfile& RawProfile,
                                       const std::vector<FTricksitLandmarkDef>* OptionalWorldLandmarks)
{
	FSledFullProfile Profile = RawProfile;
	Profile.SchemaVersion = FSledFullProfile::CurrentSchemaVersion;
	Profile.Tuning.ClampAndSanitize();
	Profile.Keybinds.SanitizeDefaults();
	Profile.HudStyle.ClampAndSanitize();

	const std::string TuningJson = IndentJsonBlock(SerializeConfigToJson(Profile.Tuning), "  ");

	std::ostringstream Out;
	Out << std::setprecision(9);
	Out << "{\n";
	Out << "  \"SchemaVersion\": " << FSledFullProfile::CurrentSchemaVersion << ",\n";
	Out << "  \"Tuning\": " << TuningJson << ",\n";
	AppendKeybindsJson(Out, Profile.Keybinds);
	Out << ",\n";
	AppendHudStyleJson(Out, Profile.HudStyle);
	Out << ",\n";

	Out << "  \"GrabTricks\": [\n";
	for (size_t i = 0; i < Profile.Tricks.GrabTricks.size(); ++i)
	{
		const FGrabTrickDef& G = Profile.Tricks.GrabTricks[i];
		Out << "    {\n";
		Out << "      \"Id\": " << static_cast<int32_t>(G.Id) << ",\n";
		Out << "      \"Dir\": \"" << GetMouseDir8Name(G.Dir) << "\",\n";
		Out << "      \"Name\": \"" << EscapeJson(G.Name) << "\",\n";
		Out << "      \"Points\": " << G.Points << ",\n";
		Out << "      \"Pose\": \"" << GetPoseIdName(G.Visual.Pose) << "\",\n";
		Out << "      \"PioneerOffset\": ";
		AppendVec3Json(Out, G.Visual.PioneerOffsetCm);
		Out << ",\n";
		Out << "      \"PioneerRot\": ";
		AppendVec3Json(Out, G.Visual.PioneerRotDeg);
		Out << ",\n";
		Out << "      \"SledOffset\": ";
		AppendVec3Json(Out, G.Visual.SledOffsetCm);
		Out << ",\n";
		Out << "      \"SledRot\": ";
		AppendVec3Json(Out, G.Visual.SledRotDeg);
		Out << "\n";
		Out << "    }" << (i + 1 < Profile.Tricks.GrabTricks.size() ? "," : "") << "\n";
	}
	Out << "  ],\n";

	Out << "  \"GrindTricks\": [\n";
	for (size_t i = 0; i < Profile.Tricks.GrindTricks.size(); ++i)
	{
		const FGrindTrickDef& G = Profile.Tricks.GrindTricks[i];
		Out << "    {\n";
		Out << "      \"Id\": " << static_cast<int32_t>(G.Id) << ",\n";
		Out << "      \"Dir\": \"" << GetGrindDir9Name(G.Dir) << "\",\n";
		Out << "      \"Name\": \"" << EscapeJson(G.Name) << "\",\n";
		Out << "      \"PointsPerSec\": " << G.PointsPerSec << ",\n";
		Out << "      \"Pose\": \"" << GetPoseIdName(G.Visual.Pose) << "\",\n";
		Out << "      \"PioneerOffset\": ";
		AppendVec3Json(Out, G.Visual.PioneerOffsetCm);
		Out << ",\n";
		Out << "      \"PioneerRot\": ";
		AppendVec3Json(Out, G.Visual.PioneerRotDeg);
		Out << ",\n";
		Out << "      \"SledOffset\": ";
		AppendVec3Json(Out, G.Visual.SledOffsetCm);
		Out << ",\n";
		Out << "      \"SledRot\": ";
		AppendVec3Json(Out, G.Visual.SledRotDeg);
		Out << "\n";
		Out << "    }" << (i + 1 < Profile.Tricks.GrindTricks.size() ? "," : "") << "\n";
	}
	Out << "  ],\n";

	Out << "  \"CartFlipTricks\": [\n";
	for (size_t i = 0; i < Profile.Tricks.CartFlipTricks.size(); ++i)
	{
		const FCartFlipTrickDef& C = Profile.Tricks.CartFlipTricks[i];
		Out << "    {\n";
		Out << "      \"Id\": " << static_cast<int32_t>(C.Id) << ",\n";
		Out << "      \"Dir\": \"" << GetMouseDir8Name(C.Dir) << "\",\n";
		Out << "      \"Name\": \"" << EscapeJson(C.Name) << "\",\n";
		Out << "      \"Points\": " << C.Points << ",\n";
		Out << "      \"SpinRate\": ";
		AppendVec3Json(Out, C.SpinRateDegPerSec);
		Out << ",\n";
		Out << "      \"PopHeightCm\": " << C.PopHeightCm << ",\n";
		Out << "      \"Pose\": \"" << GetPoseIdName(C.Pose) << "\"\n";
		Out << "    }" << (i + 1 < Profile.Tricks.CartFlipTricks.size() ? "," : "") << "\n";
	}
	Out << "  ],\n";

	Out << "  \"SurfaceModifiers\": [\n";
	for (size_t i = 0; i < Profile.Tricks.SurfaceModifiers.size(); ++i)
	{
		const FGrindSurfaceModifier& M = Profile.Tricks.SurfaceModifiers[i];
		Out << "    {\n";
		Out << "      \"SurfaceKind\": \"" << GetSurfaceKindName(M.SurfaceKind) << "\",\n";
		Out << "      \"Prefix\": \"" << EscapeJson(M.Prefix) << "\",\n";
		Out << "      \"BonusPoints\": " << M.BonusPoints << "\n";
		Out << "    }" << (i + 1 < Profile.Tricks.SurfaceModifiers.size() ? "," : "") << "\n";
	}
	Out << "  ],\n";

	Out << "  \"FlipTricks\": {\n";
	Out << "    \"FrontflipName\": \"" << EscapeJson(Profile.Tricks.FlipConfig.FrontflipName) << "\",\n";
	Out << "    \"FrontflipPoints\": " << Profile.Tricks.FlipConfig.FrontflipPoints << ",\n";
	Out << "    \"BackflipName\": \"" << EscapeJson(Profile.Tricks.FlipConfig.BackflipName) << "\",\n";
	Out << "    \"BackflipPoints\": " << Profile.Tricks.FlipConfig.BackflipPoints << ",\n";
	Out << "    \"BarrelRollName\": \"" << EscapeJson(Profile.Tricks.FlipConfig.BarrelRollName) << "\",\n";
	Out << "    \"BarrelRollPoints\": " << Profile.Tricks.FlipConfig.BarrelRollPoints << ",\n";
	Out << "    \"Spin180Name\": \"" << EscapeJson(Profile.Tricks.FlipConfig.Spin180Name) << "\",\n";
	Out << "    \"Spin180Points\": " << Profile.Tricks.FlipConfig.Spin180Points << ",\n";
	Out << "    \"Spin360Name\": \"" << EscapeJson(Profile.Tricks.FlipConfig.Spin360Name) << "\",\n";
	Out << "    \"Spin360Points\": " << Profile.Tricks.FlipConfig.Spin360Points << ",\n";
	Out << "    \"Spin540Name\": \"" << EscapeJson(Profile.Tricks.FlipConfig.Spin540Name) << "\",\n";
	Out << "    \"Spin540Points\": " << Profile.Tricks.FlipConfig.Spin540Points << ",\n";
	Out << "    \"Spin720PlusName\": \"" << EscapeJson(Profile.Tricks.FlipConfig.Spin720PlusName) << "\",\n";
	Out << "    \"Spin720PlusPoints\": " << Profile.Tricks.FlipConfig.Spin720PlusPoints << "\n";
	Out << "  }";

	if (OptionalWorldLandmarks != nullptr)
	{
		Out << ",\n  \"WorldTricksitLandmarks\": [\n";
		for (size_t i = 0; i < OptionalWorldLandmarks->size(); ++i)
		{
			const FTricksitLandmarkDef& L = (*OptionalWorldLandmarks)[i];
			Out << "    {\n";
			Out << "      \"Id\": " << L.Id << ",\n";
			Out << "      \"Name\": \"" << EscapeJson(L.Name) << "\",\n";
			Out << "      \"BonusPoints\": " << L.BonusPoints << ",\n";
			Out << "      \"Condition\": \"" << ConditionToString(L.Condition) << "\",\n";
			Out << "      \"Position\": ";
			AppendVec3Json(Out, L.Position);
			Out << ",\n";
			Out << "      \"RadiusCm\": " << L.RadiusCm << ",\n";
			Out << "      \"CooldownSec\": " << L.CooldownSec << ",\n";
			Out << "      \"GapPairTag\": \"" << EscapeJson(L.GapPairTag) << "\",\n";
			Out << "      \"GapRole\": \"" << GapRoleToString(L.GapRole) << "\",\n";
			Out << "      \"VisibleDistanceCm\": " << L.VisibleDistanceCm << ",\n";
			Out << "      \"bHiddenUntilDiscovered\": " << (L.bHiddenUntilDiscovered ? "true" : "false") << "\n";
			Out << "    }" << (i + 1 < OptionalWorldLandmarks->size() ? "," : "") << "\n";
		}
		Out << "  ]";
	}

	Out << "\n}\n";
	return Out.str();
}

FSledProfileParseResult DeserializeFullProfileFromJson(const std::string& JsonText, const FSledFullProfile* SeedProfile)
{
	FSledProfileParseResult Res;
	FProfileJsonParser Parser(JsonText);
	FPJsonVal Root;
	if (!Parser.ParseRoot(Root, Res.Error))
	{
		return Res;
	}
	if (Root.Kind != FPJsonVal::EKind::Object)
	{
		Res.Error = "Root JSON value must be an object.";
		return Res;
	}

	FSledFullProfile Profile = SeedProfile ? *SeedProfile : FSledFullProfile{};
	Profile.SchemaVersion = FSledFullProfile::CurrentSchemaVersion;

	// Validate SchemaVersion if explicitly supplied (supports v1..v10 full profiles)
	int32_t InputSchemaVer = FSledFullProfile::CurrentSchemaVersion;
	if (const auto VerIt = Root.ObjVal.find("SchemaVersion"); VerIt != Root.ObjVal.end())
	{
		if (VerIt->second.Kind != FPJsonVal::EKind::Number)
		{
			Res.Error = "SchemaVersion must be numeric.";
			return Res;
		}
		if (!std::isfinite(VerIt->second.NumVal) || VerIt->second.NumVal < 1.0 ||
		    VerIt->second.NumVal > static_cast<double>(FSledFullProfile::CurrentSchemaVersion))
		{
			Res.Error = "Unsupported SchemaVersion (expected 1..10).";
			return Res;
		}
		InputSchemaVer = ClampDoubleToInt32(VerIt->second.NumVal, 1, FSledFullProfile::CurrentSchemaVersion);
	}

	// Tuning: either nested "Tuning" object (v2+) or root-level tuning JSON (v1 config.json)
	if (const auto TuningIt = Root.ObjVal.find("Tuning"); TuningIt != Root.ObjVal.end())
	{
		if (TuningIt->second.Kind != FPJsonVal::EKind::Object)
		{
			Res.Error = "\"Tuning\" must be a JSON object.";
			return Res;
		}
		const std::string SubJson =
		    JsonText.substr(TuningIt->second.RawStart, TuningIt->second.RawEnd - TuningIt->second.RawStart);
		const FSledConfigParseResult TuningRes = DeserializeConfigFromJson(SubJson);
		if (!TuningRes.bOk)
		{
			Res.Error = "Invalid Tuning section: " + TuningRes.Error;
			return Res;
		}
		Profile.Tuning = TuningRes.Config;
	}
	else
	{
		// Check if root contains known v1 config keys such as MaxSpeedCmPerSec
		const bool bHasTrickSections = Root.ObjVal.find("GrabTricks") != Root.ObjVal.end() ||
		                               Root.ObjVal.find("GrindTricks") != Root.ObjVal.end() ||
		                               Root.ObjVal.find("FlipTricks") != Root.ObjVal.end();
		if (!bHasTrickSections)
		{
			const FSledConfigParseResult TuningRes = DeserializeConfigFromJson(JsonText);
			if (TuningRes.bOk)
			{
				Profile.Tuning = TuningRes.Config;
			}
		}
	}

	// Optional root-level ComboGraceSec / WipeoutDurationSec (from v1 tricks.json)
	if (const auto It = Root.ObjVal.find("ComboGraceSec");
	    It != Root.ObjVal.end() && It->second.Kind == FPJsonVal::EKind::Number)
	{
		Profile.Tuning.ComboGraceSec = It->second.NumVal;
	}
	if (const auto It = Root.ObjVal.find("WipeoutDurationSec");
	    It != Root.ObjVal.end() && It->second.Kind == FPJsonVal::EKind::Number)
	{
		Profile.Tuning.WipeoutDurationSec = It->second.NumVal;
	}

	// Migrate untouched v1..v4 wild default air-flip tuning to intentional v5 SKATE/THPS pacing.
	if (InputSchemaVer <= 4 && std::fabs(Profile.Tuning.AirPitchAccelRad - 22.0) < 1e-6 &&
	    std::fabs(Profile.Tuning.AirRollAccelRad - 26.0) < 1e-6 &&
	    std::fabs(Profile.Tuning.AirYawAccelRad - 16.0) < 1e-6 &&
	    std::fabs(Profile.Tuning.AirMaxAngSpeedRad - 9.5) < 1e-6)
	{
		Profile.Tuning.AirPitchAccelRad = 14.5;
		Profile.Tuning.AirRollAccelRad = 16.0;
		Profile.Tuning.AirYawAccelRad = 12.5;
		Profile.Tuning.AirMaxAngSpeedRad = 5.8;
		Profile.Tuning.AirReleaseDamping = 10.5;
		Profile.Tuning.AirAutoLevelStiffness = 14.0;
		Profile.Tuning.AirAutoLevelDamping = 6.2;
	}
	if (InputSchemaVer <= 5 && std::fabs(Profile.Tuning.TrickMinCommitSec - 0.18) < 1e-6)
	{
		Profile.Tuning.TrickMinCommitSec = 0.40;
	}
	if (InputSchemaVer <= 6)
	{
		// Upgrade untouched v5/v6 defaults to v7 higher-stakes rotation/flip speeds, grind nerf, and sticky vert.
		if (std::fabs(Profile.Tuning.AirPitchAccelRad - 14.5) < 1e-6 &&
		    std::fabs(Profile.Tuning.AirRollAccelRad - 16.0) < 1e-6 &&
		    std::fabs(Profile.Tuning.AirYawAccelRad - 12.5) < 1e-6 &&
		    std::fabs(Profile.Tuning.AirMaxAngSpeedRad - 5.8) < 1e-6)
		{
			Profile.Tuning.AirPitchAccelRad = 11.8;
			Profile.Tuning.AirRollAccelRad = 13.0;
			Profile.Tuning.AirYawAccelRad = 10.5;
			Profile.Tuning.AirMaxAngSpeedRad = 4.8;
		}
		if (std::fabs(Profile.Tuning.GrindStallSpeedCmPerSec - 110.0) < 1e-6)
		{
			Profile.Tuning.GrindStallSpeedCmPerSec = 10.0;
		}
		if (std::fabs(Profile.Tuning.GrindMinEntrySpeedCmPerSec - 160.0) < 1e-6)
		{
			Profile.Tuning.GrindMinEntrySpeedCmPerSec = 170.0;
		}
		if (std::fabs(Profile.Tuning.GrindFrictionDecelCmPerSec2 - 40.0) < 1e-6)
		{
			Profile.Tuning.GrindFrictionDecelCmPerSec2 = 55.0;
		}
		if (std::fabs(Profile.Tuning.VertRampSnapStrength - 0.75) < 1e-6)
		{
			Profile.Tuning.VertRampSnapStrength = 1.0;
		}
	}
	if (InputSchemaVer <= 7)
	{
		// Dial back v0.10.1 aggressive bump-stop / nose-rocker values that catapulted steep homemade mega-pipe lips.
		if (std::fabs(Profile.Tuning.BumpStopMultiplier - 3.8) < 1e-4)
		{
			Profile.Tuning.BumpStopMultiplier = 2.4;
		}
		if (std::fabs(Profile.Tuning.NoseRockerBoost - 1.6) < 1e-4)
		{
			Profile.Tuning.NoseRockerBoost = 1.25;
		}
	}
	if (InputSchemaVer <= 9)
	{
		// Restore vert ramp participation if previously zeroed under the legacy force-based model.
		if (Profile.Tuning.VertRampSnapStrength < 0.05)
		{
			Profile.Tuning.VertRampSnapStrength = 1.0;
		}
	}
	Profile.Tuning.ClampAndSanitize();

	// Keybinds + legacy v2/v3/v4 & v10 migration
	ParseKeybindsSection(Root, InputSchemaVer, Profile.Keybinds);

	// HudStyle & Vanilla UI Hiding
	ParseHudStyleSection(Root, InputSchemaVer, Profile.HudStyle);

	// GrabTricks (supports full 9 or partial overrides)
	if (const auto GrabIt = Root.ObjVal.find("GrabTricks");
	    GrabIt != Root.ObjVal.end() && GrabIt->second.Kind == FPJsonVal::EKind::Array)
	{
		for (const FPJsonVal& Item : GrabIt->second.ArrVal)
		{
			if (Item.Kind != FPJsonVal::EKind::Object)
			{
				continue;
			}
			FGrabTrickDef* Target = nullptr;
			if (const auto IdIt = Item.ObjVal.find("Id");
			    IdIt != Item.ObjVal.end() && IdIt->second.Kind == FPJsonVal::EKind::Number)
			{
				const uint8_t Id = static_cast<uint8_t>(ClampDoubleToInt32(IdIt->second.NumVal, 0, 255));
				Target = FindMutableGrabTrickById(Profile.Tricks, Id);
			}
			EMouseDir8 ParsedDir = EMouseDir8::Neutral;
			bool bHasDir = false;
			if (const auto DirIt = Item.ObjVal.find("Dir");
			    DirIt != Item.ObjVal.end() && DirIt->second.Kind == FPJsonVal::EKind::String)
			{
				bHasDir = ParseMouseDir8(DirIt->second.StrVal, ParsedDir);
			}
			if (!Target && bHasDir)
			{
				for (FGrabTrickDef& G : Profile.Tricks.GrabTricks)
				{
					if (G.Dir == ParsedDir)
					{
						Target = &G;
						break;
					}
				}
			}
			if (!Target)
			{
				continue;
			}
			if (bHasDir)
			{
				SwapGrabTrickDir(Profile.Tricks, Target->Id, ParsedDir);
			}
			ParseStringField(Item, "Name", Target->Name);
			ParseIntField(Item, "Points", Target->Points, 0, 100000);
			ParseVisualFields(Item, Target->Visual);
		}
	}

	// GrindTricks (supports full 9 or partial v1 5-way overrides while keeping diagonals!)
	if (const auto GrindIt = Root.ObjVal.find("GrindTricks");
	    GrindIt != Root.ObjVal.end() && GrindIt->second.Kind == FPJsonVal::EKind::Array)
	{
		for (const FPJsonVal& Item : GrindIt->second.ArrVal)
		{
			if (Item.Kind != FPJsonVal::EKind::Object)
			{
				continue;
			}
			FGrindTrickDef* Target = nullptr;
			if (const auto IdIt = Item.ObjVal.find("Id");
			    IdIt != Item.ObjVal.end() && IdIt->second.Kind == FPJsonVal::EKind::Number)
			{
				const uint8_t Id = static_cast<uint8_t>(ClampDoubleToInt32(IdIt->second.NumVal, 0, 255));
				Target = FindMutableGrindTrickById(Profile.Tricks, Id);
			}
			EGrindDir9 ParsedDir = EGrindDir9::Neutral;
			bool bHasDir = false;
			if (const auto DirIt = Item.ObjVal.find("Dir");
			    DirIt != Item.ObjVal.end() && DirIt->second.Kind == FPJsonVal::EKind::String)
			{
				bHasDir = ParseGrindDir9(DirIt->second.StrVal, ParsedDir);
			}
			if (!Target && bHasDir)
			{
				for (FGrindTrickDef& G : Profile.Tricks.GrindTricks)
				{
					if (G.Dir == ParsedDir)
					{
						Target = &G;
						break;
					}
				}
			}
			if (!Target)
			{
				continue;
			}
			if (bHasDir)
			{
				SwapGrindTrickDir(Profile.Tricks, Target->Id, ParsedDir);
			}
			ParseStringField(Item, "Name", Target->Name);
			ParseIntField(Item, "PointsPerSec", Target->PointsPerSec, 0, 50000);
			ParseVisualFields(Item, Target->Visual);
		}
	}

	// CartFlipTricks (supports full 9 or partial overrides)
	if (const auto FlipCartIt = Root.ObjVal.find("CartFlipTricks");
	    FlipCartIt != Root.ObjVal.end() && FlipCartIt->second.Kind == FPJsonVal::EKind::Array)
	{
		for (const FPJsonVal& Item : FlipCartIt->second.ArrVal)
		{
			if (Item.Kind != FPJsonVal::EKind::Object)
			{
				continue;
			}
			FCartFlipTrickDef* Target = nullptr;
			if (const auto IdIt = Item.ObjVal.find("Id");
			    IdIt != Item.ObjVal.end() && IdIt->second.Kind == FPJsonVal::EKind::Number)
			{
				const uint8_t Id = static_cast<uint8_t>(ClampDoubleToInt32(IdIt->second.NumVal, 0, 255));
				Target = FindMutableCartFlipTrickById(Profile.Tricks, Id);
			}
			EMouseDir8 ParsedDir = EMouseDir8::Neutral;
			bool bHasDir = false;
			if (const auto DirIt = Item.ObjVal.find("Dir");
			    DirIt != Item.ObjVal.end() && DirIt->second.Kind == FPJsonVal::EKind::String)
			{
				bHasDir = ParseMouseDir8(DirIt->second.StrVal, ParsedDir);
			}
			if (!Target && bHasDir)
			{
				for (FCartFlipTrickDef& C : Profile.Tricks.CartFlipTricks)
				{
					if (C.Dir == ParsedDir)
					{
						Target = &C;
						break;
					}
				}
			}
			if (!Target)
			{
				continue;
			}
			if (bHasDir)
			{
				SwapCartFlipTrickDir(Profile.Tricks, Target->Id, ParsedDir);
			}
			ParseStringField(Item, "Name", Target->Name);
			ParseIntField(Item, "Points", Target->Points, 0, 100000);
			ParseVec3Array(Item, "SpinRate", Target->SpinRateDegPerSec, -2000.0, 2000.0);
			if ((InputSchemaVer <= 4 && ApproxVec3(Target->SpinRateDegPerSec, LegacyV4CartFlipSpinRate(Target->Id))) ||
			    (InputSchemaVer <= 6 && ApproxVec3(Target->SpinRateDegPerSec, LegacyV6CartFlipSpinRate(Target->Id))))
			{
				if (const FCartFlipTrickDef* FreshDefault = FindCartFlipTrickById(Target->Id))
				{
					Target->SpinRateDegPerSec = FreshDefault->SpinRateDegPerSec;
				}
			}
			ParseDoubleField(Item, "PopHeightCm", Target->PopHeightCm, 0.0, 100.0);
			if (const auto PoseIt = Item.ObjVal.find("Pose");
			    PoseIt != Item.ObjVal.end() && PoseIt->second.Kind == FPJsonVal::EKind::String)
			{
				EPioneerPoseId ParsedPose = Target->Pose;
				if (ParsePoseId(PoseIt->second.StrVal, ParsedPose))
				{
					Target->Pose = ParsedPose;
				}
			}
		}
	}

	// SurfaceModifiers
	if (const auto ModIt = Root.ObjVal.find("SurfaceModifiers");
	    ModIt != Root.ObjVal.end() && ModIt->second.Kind == FPJsonVal::EKind::Array)
	{
		for (const FPJsonVal& Item : ModIt->second.ArrVal)
		{
			if (Item.Kind != FPJsonVal::EKind::Object)
			{
				continue;
			}
			const auto KindIt = Item.ObjVal.find("SurfaceKind");
			if (KindIt == Item.ObjVal.end() || KindIt->second.Kind != FPJsonVal::EKind::String)
			{
				continue;
			}
			EGrindSurfaceKind Kind = EGrindSurfaceKind::None;
			if (!ParseSurfaceKind(KindIt->second.StrVal, Kind))
			{
				continue;
			}
			FGrindSurfaceModifier* Mod = FindMutableGrindSurfaceModifier(Profile.Tricks, Kind);
			if (!Mod)
			{
				continue;
			}
			ParseStringField(Item, "Prefix", Mod->Prefix);
			ParseIntField(Item, "BonusPoints", Mod->BonusPoints, 0, 50000);
		}
	}

	// FlipTricks
	if (const auto FlipIt = Root.ObjVal.find("FlipTricks");
	    FlipIt != Root.ObjVal.end() && FlipIt->second.Kind == FPJsonVal::EKind::Object)
	{
		const FPJsonVal& F = FlipIt->second;
		FFlipTrickConfig& C = Profile.Tricks.FlipConfig;
		ParseStringField(F, "FrontflipName", C.FrontflipName);
		ParseIntField(F, "FrontflipPoints", C.FrontflipPoints, 0, 100000);
		ParseStringField(F, "BackflipName", C.BackflipName);
		ParseIntField(F, "BackflipPoints", C.BackflipPoints, 0, 100000);
		ParseStringField(F, "BarrelRollName", C.BarrelRollName);
		ParseIntField(F, "BarrelRollPoints", C.BarrelRollPoints, 0, 100000);
		ParseStringField(F, "Spin180Name", C.Spin180Name);
		ParseIntField(F, "Spin180Points", C.Spin180Points, 0, 100000);
		ParseStringField(F, "Spin360Name", C.Spin360Name);
		ParseIntField(F, "Spin360Points", C.Spin360Points, 0, 100000);
		ParseStringField(F, "Spin540Name", C.Spin540Name);
		ParseIntField(F, "Spin540Points", C.Spin540Points, 0, 100000);
		ParseStringField(F, "Spin720PlusName", C.Spin720PlusName);
		ParseIntField(F, "Spin720PlusPoints", C.Spin720PlusPoints, 0, 100000);
	}

	Res.bOk = true;
	Res.Profile = std::move(Profile);
	return Res;
}

std::string SerializeUserSettingsToJson(const FSledHudStyleConfig& RawHud, const FSledKeybindConfig& RawKeybinds,
                                        const FSledTuningConfig& RawAudioOnlyTuning)
{
	FSledHudStyleConfig Hud = RawHud;
	Hud.ClampAndSanitize();
	FSledKeybindConfig Keybinds = RawKeybinds;
	Keybinds.SanitizeDefaults();
	FSledTuningConfig AudioTuning = RawAudioOnlyTuning;
	AudioTuning.ClampAndSanitize();

	std::ostringstream Out;
	Out << std::setprecision(9);
	Out << "{\n";
	Out << "  \"SchemaVersion\": " << FSledFullProfile::CurrentSchemaVersion << ",\n";
	AppendKeybindsJson(Out, Keybinds);
	Out << ",\n";
	AppendHudStyleJson(Out, Hud);
	Out << ",\n";
	Out << "  \"Audio\": {\n";
	Out << "    \"SfxVolume\": " << AudioTuning.SfxVolume << ",\n";
	Out << "    \"bEnableTrickAudio\": " << (AudioTuning.bEnableTrickAudio ? "true" : "false") << ",\n";
	Out << "    \"bEnableLandingSfx\": " << (AudioTuning.bEnableLandingSfx ? "true" : "false") << ",\n";
	Out << "    \"bEnableWipeoutSfx\": " << (AudioTuning.bEnableWipeoutSfx ? "true" : "false") << ",\n";
	Out << "    \"bEnableGrindSfx\": " << (AudioTuning.bEnableGrindSfx ? "true" : "false") << "\n";
	Out << "  }\n";
	Out << "}\n";
	return Out.str();
}

bool DeserializeUserSettingsFromJson(const std::string& JsonText, FSledHudStyleConfig& InOutHud,
                                     FSledKeybindConfig& InOutKeybinds, FSledTuningConfig& InOutAudioOnlyTuning,
                                     std::string& OutError)
{
	FProfileJsonParser Parser(JsonText);
	FPJsonVal Root;
	if (!Parser.ParseRoot(Root, OutError))
	{
		return false;
	}
	if (Root.Kind != FPJsonVal::EKind::Object)
	{
		OutError = "User settings JSON root must be an object.";
		return false;
	}

	int32_t InputSchemaVer = FSledFullProfile::CurrentSchemaVersion;
	if (const auto VerIt = Root.ObjVal.find("SchemaVersion"); VerIt != Root.ObjVal.end())
	{
		if (VerIt->second.Kind != FPJsonVal::EKind::Number || !std::isfinite(VerIt->second.NumVal))
		{
			OutError = "User settings SchemaVersion must be numeric.";
			return false;
		}
		InputSchemaVer = ClampDoubleToInt32(VerIt->second.NumVal, 1, FSledFullProfile::CurrentSchemaVersion);
	}

	ParseKeybindsSection(Root, InputSchemaVer, InOutKeybinds);
	ParseHudStyleSection(Root, InputSchemaVer, InOutHud);

	if (const auto AudioIt = Root.ObjVal.find("Audio");
	    AudioIt != Root.ObjVal.end() && AudioIt->second.Kind == FPJsonVal::EKind::Object)
	{
		const FPJsonVal& A = AudioIt->second;
		ParseDoubleField(A, "SfxVolume", InOutAudioOnlyTuning.SfxVolume, 0.0, 1.0);
		ParseBoolField(A, "bEnableTrickAudio", InOutAudioOnlyTuning.bEnableTrickAudio);
		ParseBoolField(A, "bEnableLandingSfx", InOutAudioOnlyTuning.bEnableLandingSfx);
		ParseBoolField(A, "bEnableWipeoutSfx", InOutAudioOnlyTuning.bEnableWipeoutSfx);
		ParseBoolField(A, "bEnableGrindSfx", InOutAudioOnlyTuning.bEnableGrindSfx);
		InOutAudioOnlyTuning.ClampAndSanitize();
	}

	return true;
}

} // namespace CupSled::Core
