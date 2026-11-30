// Contract:
// Owns: Pure ISO C++20 catalog of Grab, Grind (9-way incl. diagonals), Surface Modifiers, and Flip tricks.
// Inputs: Raw mouse deltas / grind stick inputs, EGrindSurfaceKind, or TrickId lookups against an FSledTrickCatalog.
// Outputs: Mutable/immutable trick definitions (names, points, vanilla poses, visual offsets/rotations, surface prefixes).
// Invariants: Zero UE headers, zero Windows headers, deterministic lookups; IDs stay nonzero for active tricks.
// Dependencies: Core/SledTypes.h, <cstdint>, <string>, <vector>.

#pragma once

#include "Core/SledTypes.h"

#include <cstdint>
#include <string>
#include <vector>

namespace CupSled::Core
{

enum class EPioneerPoseId : uint8_t
{
	DefaultSit = 0,
	TPose,
	SwimmingFwd,
	IdleSwimming,
	JumpIdle,
	JumpIdleFwd,
	JumpIdleBwd,
	LeanFwd,
	LeanBwd,
	LeanLeft,
	LeanRight,
	EmoteFingerguns,
	EmoteHeart,
	EmoteWave,
	EmoteThumbsUp,
	EmoteThumbsDown,
	EmoteFacePalm,
	EmotePoint,
	EmoteClap,
	SelfieIdle,
	PhotoDab,
	PhotoPraiseTheSun,
	PhotoJotaro,
	PhotoKamenRider,
	PhotoSailorMoon,
	PhotoSlavSquat,
	PhotoYamcha,
	PhotoFlex,
	PhotoCoolStance,
	PhotoFancyStance,
	PhotoProudStance,
	PhotoShinji,
	PhotoSitCrosslegged,
	PhotoSitRelaxed,
	PhotoWeCanDoIt,
	PhotoKoreanHeart,
	PhotoParry,
	HypertubeIdle,
	ParachuteIdle,
	HoverPackFlying,
	ZiplineHang,
	CrouchSlide
};

enum class EMouseDir8 : uint8_t
{
	Neutral = 0,
	N,
	NE,
	E,
	SE,
	S,
	SW,
	W,
	NW
};

enum class EGrindDir9 : uint8_t
{
	Neutral = 0,
	Forward,
	Backward,
	Left,
	Right,
	ForwardLeft,
	ForwardRight,
	BackwardLeft,
	BackwardRight
};

struct FTrickVisualSpec
{
	EPioneerPoseId Pose = EPioneerPoseId::DefaultSit;
	DVec3 PioneerOffsetCm{};
	DVec3 PioneerRotDeg{};
	DVec3 SledOffsetCm{};
	DVec3 SledRotDeg{};
};

struct FGrabTrickDef
{
	uint8_t Id = 0; // 1..9
	EMouseDir8 Dir = EMouseDir8::Neutral;
	std::string Name;
	int32_t Points = 0;
	FTrickVisualSpec Visual{};
};

struct FGrindTrickDef
{
	uint8_t Id = 0; // 21..29
	EGrindDir9 Dir = EGrindDir9::Neutral;
	std::string Name;
	int32_t PointsPerSec = 0;
	FTrickVisualSpec Visual{};
};

struct FCartFlipTrickDef
{
	uint8_t Id = 0; // 41..49
	EMouseDir8 Dir = EMouseDir8::Neutral;
	std::string Name;
	int32_t Points = 0;
	DVec3 SpinRateDegPerSec{}; // (Pitch, Yaw, Roll) deg/s
	double PopHeightCm = 24.0;
	EPioneerPoseId Pose = EPioneerPoseId::JumpIdle;
};

struct FGrindSurfaceModifier
{
	EGrindSurfaceKind SurfaceKind = EGrindSurfaceKind::None;
	std::string Prefix;
	int32_t BonusPoints = 0;
};

struct FFlipTrickConfig
{
	std::string FrontflipName = "DougFlip";
	int32_t FrontflipPoints = 300;
	std::string BackflipName = "MaddFlip";
	int32_t BackflipPoints = 350;
	std::string BarrelRollName = "SpaceGame Roll";
	int32_t BarrelRollPoints = 300;
	std::string Spin180Name = "180";
	int32_t Spin180Points = 200;
	std::string Spin360Name = "360";
	int32_t Spin360Points = 450;
	std::string Spin540Name = "540";
	int32_t Spin540Points = 750;
	std::string Spin720PlusName = "Spaghetti";
	int32_t Spin720PlusPoints = 1100;
};

struct FSledTrickCatalog
{
	std::vector<FGrabTrickDef> GrabTricks;
	std::vector<FGrindTrickDef> GrindTricks;
	std::vector<FCartFlipTrickDef> CartFlipTricks;
	std::vector<FGrindSurfaceModifier> SurfaceModifiers;
	FFlipTrickConfig FlipConfig{};
};

inline constexpr uint8_t kNeutralCartFlipId = 41;

FSledTrickCatalog MakeDefaultTrickCatalog();
const FSledTrickCatalog& GetDefaultTrickCatalog();

const std::vector<FGrabTrickDef>& GetDefaultGrabTricks();
const std::vector<FGrindTrickDef>& GetDefaultGrindTricks();
const std::vector<FCartFlipTrickDef>& GetDefaultCartFlipTricks();
const std::vector<FGrindSurfaceModifier>& GetDefaultSurfaceModifiers();
const FFlipTrickConfig& GetDefaultFlipTrickConfig();

const FGrabTrickDef* FindGrabTrickByDir(const FSledTrickCatalog& Catalog, EMouseDir8 Dir);
const FGrabTrickDef* FindGrabTrickById(const FSledTrickCatalog& Catalog, uint8_t TrickId);
FGrabTrickDef* FindMutableGrabTrickById(FSledTrickCatalog& Catalog, uint8_t TrickId);

const FGrindTrickDef* FindGrindTrickByDir(const FSledTrickCatalog& Catalog, EGrindDir9 Dir);
const FGrindTrickDef* FindGrindTrickById(const FSledTrickCatalog& Catalog, uint8_t TrickId);
FGrindTrickDef* FindMutableGrindTrickById(FSledTrickCatalog& Catalog, uint8_t TrickId);

const FCartFlipTrickDef* FindCartFlipTrickByDir(const FSledTrickCatalog& Catalog, EMouseDir8 Dir);
const FCartFlipTrickDef* FindCartFlipTrickById(const FSledTrickCatalog& Catalog, uint8_t TrickId);
FCartFlipTrickDef* FindMutableCartFlipTrickById(FSledTrickCatalog& Catalog, uint8_t TrickId);

const FGrindSurfaceModifier* FindGrindSurfaceModifier(const FSledTrickCatalog& Catalog, EGrindSurfaceKind SurfaceKind);
FGrindSurfaceModifier* FindMutableGrindSurfaceModifier(FSledTrickCatalog& Catalog, EGrindSurfaceKind SurfaceKind);

// Convenience overloads against GetDefaultTrickCatalog()
const FGrabTrickDef* FindGrabTrickByDir(EMouseDir8 Dir);
const FGrabTrickDef* FindGrabTrickById(uint8_t TrickId);
const FGrindTrickDef* FindGrindTrickByDir(EGrindDir9 Dir);
const FGrindTrickDef* FindGrindTrickById(uint8_t TrickId);
const FCartFlipTrickDef* FindCartFlipTrickByDir(EMouseDir8 Dir);
const FCartFlipTrickDef* FindCartFlipTrickById(uint8_t TrickId);
const FGrindSurfaceModifier* FindGrindSurfaceModifier(EGrindSurfaceKind SurfaceKind);

// Swap slot direction assignments 1:1 between TrickId and whichever trick currently holds NewDir
bool SwapGrabTrickDir(FSledTrickCatalog& Catalog, uint8_t TrickId, EMouseDir8 NewDir);
bool SwapGrindTrickDir(FSledTrickCatalog& Catalog, uint8_t TrickId, EGrindDir9 NewDir);
bool SwapCartFlipTrickDir(FSledTrickCatalog& Catalog, uint8_t TrickId, EMouseDir8 NewDir);

// Maps mouse 8-way compass direction into 9-way grind direction for mouse-controlled grinds
EGrindDir9 MapMouseDir8ToGrindDir9(EMouseDir8 Dir);

// Enumeration and string serialization helpers for poses, directions, and grind surfaces
const std::vector<EPioneerPoseId>& GetAllPoseIds();
const char* GetPoseAssetName(EPioneerPoseId Pose);
const char* GetPoseIdName(EPioneerPoseId Pose);
const char* GetPoseDisplayLabel(EPioneerPoseId Pose);
bool ParsePoseId(const std::string& Str, EPioneerPoseId& OutPose);

const char* GetMouseDir8Name(EMouseDir8 Dir);
bool ParseMouseDir8(const std::string& Str, EMouseDir8& OutDir);

const char* GetGrindDir9Name(EGrindDir9 Dir);
bool ParseGrindDir9(const std::string& Str, EGrindDir9& OutDir);

const char* GetSurfaceKindName(EGrindSurfaceKind Kind);
bool ParseSurfaceKind(const std::string& Str, EGrindSurfaceKind& OutKind);

// Accumulates relative mouse deltas around a click-created (0, 0) virtual center with zero decay,
// clamped to a circular pad of MaxRadius so mid-air trick switching stays responsive.
void AccumulateMouseGrabOffset(double& InOutX, double& InOutY, double DeltaX, double DeltaY, double MaxRadius = 42.0);

// Maps mouse offset (+X right -> East, +Y up -> North) to 8-way compass or Neutral inside Deadzone.
EMouseDir8 ClassifyMouseGrabDirection(double AccumX, double AccumY, double Deadzone = 12.0);

// Maps WASD input during a Shift-held grind into 9-way grind stance (including diagonals).
EGrindDir9 ClassifyGrindDirection(double Throttle, double Brake, double Steer);

// Ground circular mouse gesture detector for Reverts (hold LMB + draw ~240 deg circle).
struct FSledRevertGestureState
{
	bool bHasPrevDir = false;
	double PrevAngleRad = 0.0;
	double SignedSweepRad = 0.0;
	double PathLength = 0.0;
	double IdleSec = 0.0;
};

void ResetRevertCircleGesture(FSledRevertGestureState& State);
void DecayRevertCircleGesture(FSledRevertGestureState& State, double Dt);
// Returns +1 for clockwise (turn right) circle, -1 for counter-clockwise (turn left), or 0 if not yet triggered.
int8_t AccumulateRevertCircleGesture(FSledRevertGestureState& State, double DeltaX, double DeltaY);

} // namespace CupSled::Core
