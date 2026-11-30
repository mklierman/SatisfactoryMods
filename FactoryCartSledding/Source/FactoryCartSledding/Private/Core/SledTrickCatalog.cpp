#include "Core/SledTrickCatalog.h"
#include "Core/SledMath.h"

#include <cctype>
#include <cmath>

namespace CupSled::Core
{

namespace
{

std::string ToLowerAsciiLocal(const std::string& In)
{
	std::string Out = In;
	for (char& Ch : Out)
	{
		Ch = static_cast<char>(std::tolower(static_cast<unsigned char>(Ch)));
	}
	return Out;
}

const std::vector<EPioneerPoseId> kAllPoseIds = {
    EPioneerPoseId::DefaultSit,        EPioneerPoseId::TPose,           EPioneerPoseId::SwimmingFwd,
    EPioneerPoseId::IdleSwimming,      EPioneerPoseId::JumpIdle,        EPioneerPoseId::JumpIdleFwd,
    EPioneerPoseId::JumpIdleBwd,       EPioneerPoseId::LeanFwd,         EPioneerPoseId::LeanBwd,
    EPioneerPoseId::LeanLeft,          EPioneerPoseId::LeanRight,       EPioneerPoseId::EmoteFingerguns,
    EPioneerPoseId::EmoteHeart,        EPioneerPoseId::EmoteWave,       EPioneerPoseId::EmoteThumbsUp,
    EPioneerPoseId::EmoteThumbsDown,   EPioneerPoseId::EmoteFacePalm,   EPioneerPoseId::EmotePoint,
    EPioneerPoseId::EmoteClap,         EPioneerPoseId::SelfieIdle,      EPioneerPoseId::PhotoDab,
    EPioneerPoseId::PhotoPraiseTheSun, EPioneerPoseId::PhotoJotaro,     EPioneerPoseId::PhotoKamenRider,
    EPioneerPoseId::PhotoSailorMoon,   EPioneerPoseId::PhotoSlavSquat,  EPioneerPoseId::PhotoYamcha,
    EPioneerPoseId::PhotoFlex,         EPioneerPoseId::PhotoCoolStance, EPioneerPoseId::PhotoFancyStance,
    EPioneerPoseId::PhotoProudStance,  EPioneerPoseId::PhotoShinji,     EPioneerPoseId::PhotoSitCrosslegged,
    EPioneerPoseId::PhotoSitRelaxed,   EPioneerPoseId::PhotoWeCanDoIt,  EPioneerPoseId::PhotoKoreanHeart,
    EPioneerPoseId::PhotoParry,        EPioneerPoseId::HypertubeIdle,   EPioneerPoseId::ParachuteIdle,
    EPioneerPoseId::HoverPackFlying,   EPioneerPoseId::ZiplineHang,     EPioneerPoseId::CrouchSlide};

FSledTrickCatalog BuildDefaultCatalog()
{
	FSledTrickCatalog C;
	C.GrabTricks = {
	    {1,
	     EMouseDir8::Neutral,
	     "",
	     450,
	     {EPioneerPoseId::DefaultSit, {0.0, 0.0, 0.0}, {0.0, 0.0, 0.0}, {0.0, 0.0, 0.0}, {0.0, 0.0, 0.0}}},
	    {2,
	     EMouseDir8::N,
	     "Doug Air",
	     400,
	     {EPioneerPoseId::TPose, {0.0, 0.0, 0.0}, {0.0, 0.0, 0.0}, {48.0, -78.0, 24.0}, {90.0, -97.0, 0.0}}},
	    {3,
	     EMouseDir8::NE,
	     "GladOS 2CU",
	     350,
	     {EPioneerPoseId::PhotoFancyStance, {0.0, 0.0, 12.0}, {0.0, 0.0, 0.0}, {0.0, 0.0, -18.0}, {-14.0, 22.0, 24.0}}},
	    {4,
	     EMouseDir8::E,
	     "R Nova Curve",
	     220,
	     {EPioneerPoseId::EmotePoint, {0.0, 12.0, 4.0}, {0.0, 60.0, 0.0}, {30.0, 18.0, -24.0}, {8.0, 54.0, 0.0}}},
	    {5,
	     EMouseDir8::SE,
	     "Dog",
	     350,
	     {EPioneerPoseId::EmoteClap,
	      {16.0, 0.0, -80.0},
	      {-46.0, -52.0, 90.0},
	      {-74.0, 36.0, -18.0},
	      {-84.0, -32.0, 170.0}}},
	    {6,
	     EMouseDir8::S,
	     "Jimmy No Handz",
	     200,
	     {EPioneerPoseId::PhotoPraiseTheSun, {-204.0, 0.0, 78.0}, {-76.0, 0.0, 0.0}, {0.0, 0.0, 0.0}, {0.0, 0.0, 0.0}}},
	    {7,
	     EMouseDir8::SW,
	     "Casper Kick",
	     350,
	     {EPioneerPoseId::PhotoDab, {132.0, 30.0, 84.0}, {0.0, -65.0, -86.0}, {6.0, -12.0, 6.0}, {0.0, 0.0, 180.0}}},
	    {8,
	     EMouseDir8::W,
	     "L Nova Curve",
	     220,
	     {EPioneerPoseId::EmotePoint, {0.0, 0.0, 0.0}, {0.0, -60.0, 0.0}, {30.0, 18.0, -36.0}, {0.0, -54.0, 0.0}}},
	    {9,
	     EMouseDir8::NW,
	     "Robbs Power",
	     350,
	     {EPioneerPoseId::PhotoKamenRider,
	      {0.0, 0.0, 0.0},
	      {0.0, 0.0, 0.0},
	      {54.0, -84.0, 24.0},
	      {105.0, -100.0, -25.0}}}};

	C.GrindTricks = {
	    {21,
	     EGrindDir9::Neutral,
	     "",
	     120,
	     {EPioneerPoseId::DefaultSit, {0.0, 0.0, 0.0}, {0.0, 0.0, 0.0}, {0.0, 0.0, 0.0}, {0.0, 0.0, 0.0}}},
	    {22,
	     EGrindDir9::Backward,
	     "Tip Toe",
	     180,
	     {EPioneerPoseId::LeanFwd, {-38.0, 0.0, 48.0}, {-12.0, 0.0, 0.0}, {0.0, 0.0, 6.0}, {32.0, 0.0, 0.0}}},
	    {23,
	     EGrindDir9::Forward,
	     "Milk Grind",
	     180,
	     {EPioneerPoseId::LeanBwd, {-10.0, 0.0, 0.0}, {12.0, 0.0, 0.0}, {0.0, 0.0, 6.0}, {-30.0, 0.0, 0.0}}},
	    {24,
	     EGrindDir9::Left,
	     "Diconnect",
	     220,
	     {EPioneerPoseId::PhotoFlex, {0.0, 0.0, 226.0}, {-180.0, 18.0, 0.0}, {48.0, -18.0, 0.0}, {43.0, -79.0, 0.0}}},
	    {25,
	     EGrindDir9::Right,
	     "Infinite Zoop",
	     220,
	     {EPioneerPoseId::LeanRight, {0.0, 0.0, 4.0}, {0.0, 78.0, 0.0}, {-2.0, 120.0, 2.0}, {0.0, 88.0, 10.0}}},
	    {26,
	     EGrindDir9::ForwardLeft,
	     "Natro&Cheez",
	     250,
	     {EPioneerPoseId::LeanLeft, {8.0, -6.0, 2.0}, {-12.0, -45.0, -8.0}, {66.0, 14.0, -36.0}, {30.0, -63.0, -7.0}}},
	    {27,
	     EGrindDir9::ForwardRight,
	     "Trolly Loko",
	     250,
	     {EPioneerPoseId::LeanRight, {0.0, 0.0, 0.0}, {0.0, 0.0, 0.0}, {72.0, 48.0, -24.0}, {83.0, 4.0, -18.0}}},
	    {28,
	     EGrindDir9::BackwardLeft,
	     "Shanny's Judgement",
	     250,
	     {EPioneerPoseId::EmoteFacePalm, {0.0, 0.0, 36.0}, {0.0, 18.0, 0.0}, {42.0, -18.0, -12.0}, {32.0, 22.0, 0.0}}},
	    {29,
	     EGrindDir9::BackwardRight,
	     "Chillin U",
	     250,
	     {EPioneerPoseId::CrouchSlide, {0.0, -18.0, 24.0}, {0.0, 0.0, 0.0}, {0.0, 0.0, 0.0}, {0.0, 0.0, 0.0}}}};

	C.SurfaceModifiers = {{EGrindSurfaceKind::Pipeline, "Gursoy", 150},
	                      {EGrindSurfaceKind::Beam, "XSEIDET", 120},
	                      {EGrindSurfaceKind::RailroadTrack, "Dynamic Trains", 0},
	                      {EGrindSurfaceKind::Hypertube, "Tube", 100},
	                      {EGrindSurfaceKind::ConveyorBelt, "Spaghetti", 100}};

	C.CartFlipTricks = {
	    {41, EMouseDir8::Neutral, "", 200, {0.0, 0.0, 0.0}, 0.0, EPioneerPoseId::DefaultSit},
	    {42, EMouseDir8::S, "Impossible", 450, {-400.0, 0.0, 0.0}, 90.0, EPioneerPoseId::SwimmingFwd},
	    {43, EMouseDir8::SE, "BS Shuv-It", 500, {0.0, 385.0, 0.0}, 26.0, EPioneerPoseId::PhotoJotaro},
	    {44, EMouseDir8::W, "Heel Flip", 300, {0.0, 0.0, 410.0}, 24.0, EPioneerPoseId::LeanRight},
	    {45, EMouseDir8::NW, "360 heel", 550, {0.0, -400.0, 400.0}, 28.0, EPioneerPoseId::PhotoDab},
	    {46, EMouseDir8::N, "Front Impossible", 280, {270.0, 0.0, 0.0}, 90.0, EPioneerPoseId::PhotoParry},
	    {47, EMouseDir8::NE, "360 Flip", 500, {0.0, -360.0, -360.0}, 54.0, EPioneerPoseId::PhotoFlex},
	    {48, EMouseDir8::E, "Kickflip", 320, {0.0, 0.0, -410.0}, 24.0, EPioneerPoseId::LeanLeft},
	    {49, EMouseDir8::SW, "FS Shuv-It", 280, {0.0, -360.0, 0.0}, 52.0, EPioneerPoseId::PhotoDab}};

	C.FlipConfig = FFlipTrickConfig{};
	return C;
}

} // namespace

FSledTrickCatalog MakeDefaultTrickCatalog()
{
	return BuildDefaultCatalog();
}

const FSledTrickCatalog& GetDefaultTrickCatalog()
{
	static const FSledTrickCatalog kDefaultCatalog = BuildDefaultCatalog();
	return kDefaultCatalog;
}

const std::vector<FGrabTrickDef>& GetDefaultGrabTricks()
{
	return GetDefaultTrickCatalog().GrabTricks;
}

const std::vector<FGrindTrickDef>& GetDefaultGrindTricks()
{
	return GetDefaultTrickCatalog().GrindTricks;
}

const std::vector<FCartFlipTrickDef>& GetDefaultCartFlipTricks()
{
	return GetDefaultTrickCatalog().CartFlipTricks;
}

const std::vector<FGrindSurfaceModifier>& GetDefaultSurfaceModifiers()
{
	return GetDefaultTrickCatalog().SurfaceModifiers;
}

const FFlipTrickConfig& GetDefaultFlipTrickConfig()
{
	return GetDefaultTrickCatalog().FlipConfig;
}

const FGrabTrickDef* FindGrabTrickByDir(const FSledTrickCatalog& Catalog, EMouseDir8 Dir)
{
	for (const FGrabTrickDef& T : Catalog.GrabTricks)
	{
		if (T.Dir == Dir)
		{
			return &T;
		}
	}
	return nullptr;
}

const FGrabTrickDef* FindGrabTrickById(const FSledTrickCatalog& Catalog, uint8_t TrickId)
{
	for (const FGrabTrickDef& T : Catalog.GrabTricks)
	{
		if (T.Id == TrickId)
		{
			return &T;
		}
	}
	return nullptr;
}

FGrabTrickDef* FindMutableGrabTrickById(FSledTrickCatalog& Catalog, uint8_t TrickId)
{
	for (FGrabTrickDef& T : Catalog.GrabTricks)
	{
		if (T.Id == TrickId)
		{
			return &T;
		}
	}
	return nullptr;
}

const FGrindTrickDef* FindGrindTrickByDir(const FSledTrickCatalog& Catalog, EGrindDir9 Dir)
{
	for (const FGrindTrickDef& T : Catalog.GrindTricks)
	{
		if (T.Dir == Dir)
		{
			return &T;
		}
	}
	return nullptr;
}

const FGrindTrickDef* FindGrindTrickById(const FSledTrickCatalog& Catalog, uint8_t TrickId)
{
	for (const FGrindTrickDef& T : Catalog.GrindTricks)
	{
		if (T.Id == TrickId)
		{
			return &T;
		}
	}
	return nullptr;
}

FGrindTrickDef* FindMutableGrindTrickById(FSledTrickCatalog& Catalog, uint8_t TrickId)
{
	for (FGrindTrickDef& T : Catalog.GrindTricks)
	{
		if (T.Id == TrickId)
		{
			return &T;
		}
	}
	return nullptr;
}

const FGrindSurfaceModifier* FindGrindSurfaceModifier(const FSledTrickCatalog& Catalog, EGrindSurfaceKind SurfaceKind)
{
	for (const FGrindSurfaceModifier& Mod : Catalog.SurfaceModifiers)
	{
		if (Mod.SurfaceKind == SurfaceKind)
		{
			return &Mod;
		}
	}
	return nullptr;
}

const FCartFlipTrickDef* FindCartFlipTrickByDir(const FSledTrickCatalog& Catalog, EMouseDir8 Dir)
{
	for (const FCartFlipTrickDef& T : Catalog.CartFlipTricks)
	{
		if (T.Dir == Dir)
		{
			return &T;
		}
	}
	return nullptr;
}

const FCartFlipTrickDef* FindCartFlipTrickById(const FSledTrickCatalog& Catalog, uint8_t TrickId)
{
	for (const FCartFlipTrickDef& T : Catalog.CartFlipTricks)
	{
		if (T.Id == TrickId)
		{
			return &T;
		}
	}
	return nullptr;
}

FCartFlipTrickDef* FindMutableCartFlipTrickById(FSledTrickCatalog& Catalog, uint8_t TrickId)
{
	for (FCartFlipTrickDef& T : Catalog.CartFlipTricks)
	{
		if (T.Id == TrickId)
		{
			return &T;
		}
	}
	return nullptr;
}

FGrindSurfaceModifier* FindMutableGrindSurfaceModifier(FSledTrickCatalog& Catalog, EGrindSurfaceKind SurfaceKind)
{
	for (FGrindSurfaceModifier& Mod : Catalog.SurfaceModifiers)
	{
		if (Mod.SurfaceKind == SurfaceKind)
		{
			return &Mod;
		}
	}
	return nullptr;
}

const FGrabTrickDef* FindGrabTrickByDir(EMouseDir8 Dir)
{
	return FindGrabTrickByDir(GetDefaultTrickCatalog(), Dir);
}

const FGrabTrickDef* FindGrabTrickById(uint8_t TrickId)
{
	return FindGrabTrickById(GetDefaultTrickCatalog(), TrickId);
}

const FGrindTrickDef* FindGrindTrickByDir(EGrindDir9 Dir)
{
	return FindGrindTrickByDir(GetDefaultTrickCatalog(), Dir);
}

const FGrindTrickDef* FindGrindTrickById(uint8_t TrickId)
{
	return FindGrindTrickById(GetDefaultTrickCatalog(), TrickId);
}

const FCartFlipTrickDef* FindCartFlipTrickByDir(EMouseDir8 Dir)
{
	return FindCartFlipTrickByDir(GetDefaultTrickCatalog(), Dir);
}

const FCartFlipTrickDef* FindCartFlipTrickById(uint8_t TrickId)
{
	return FindCartFlipTrickById(GetDefaultTrickCatalog(), TrickId);
}

const FGrindSurfaceModifier* FindGrindSurfaceModifier(EGrindSurfaceKind SurfaceKind)
{
	return FindGrindSurfaceModifier(GetDefaultTrickCatalog(), SurfaceKind);
}

bool SwapGrabTrickDir(FSledTrickCatalog& Catalog, uint8_t TrickId, EMouseDir8 NewDir)
{
	FGrabTrickDef* Target = FindMutableGrabTrickById(Catalog, TrickId);
	if (!Target)
	{
		return false;
	}
	if (Target->Dir == NewDir)
	{
		return true;
	}
	for (FGrabTrickDef& Other : Catalog.GrabTricks)
	{
		if (Other.Id != TrickId && Other.Dir == NewDir)
		{
			Other.Dir = Target->Dir;
			break;
		}
	}
	Target->Dir = NewDir;
	return true;
}

bool SwapGrindTrickDir(FSledTrickCatalog& Catalog, uint8_t TrickId, EGrindDir9 NewDir)
{
	FGrindTrickDef* Target = FindMutableGrindTrickById(Catalog, TrickId);
	if (!Target)
	{
		return false;
	}
	if (Target->Dir == NewDir)
	{
		return true;
	}
	for (FGrindTrickDef& Other : Catalog.GrindTricks)
	{
		if (Other.Id != TrickId && Other.Dir == NewDir)
		{
			Other.Dir = Target->Dir;
			break;
		}
	}
	Target->Dir = NewDir;
	return true;
}

bool SwapCartFlipTrickDir(FSledTrickCatalog& Catalog, uint8_t TrickId, EMouseDir8 NewDir)
{
	FCartFlipTrickDef* Target = FindMutableCartFlipTrickById(Catalog, TrickId);
	if (!Target)
	{
		return false;
	}
	if (Target->Dir == NewDir)
	{
		return true;
	}
	for (FCartFlipTrickDef& Other : Catalog.CartFlipTricks)
	{
		if (Other.Id != TrickId && Other.Dir == NewDir)
		{
			Other.Dir = Target->Dir;
			break;
		}
	}
	Target->Dir = NewDir;
	return true;
}

EGrindDir9 MapMouseDir8ToGrindDir9(EMouseDir8 Dir)
{
	switch (Dir)
	{
	case EMouseDir8::N:
		return EGrindDir9::Forward;
	case EMouseDir8::NE:
		return EGrindDir9::ForwardRight;
	case EMouseDir8::E:
		return EGrindDir9::Right;
	case EMouseDir8::SE:
		return EGrindDir9::BackwardRight;
	case EMouseDir8::S:
		return EGrindDir9::Backward;
	case EMouseDir8::SW:
		return EGrindDir9::BackwardLeft;
	case EMouseDir8::W:
		return EGrindDir9::Left;
	case EMouseDir8::NW:
		return EGrindDir9::ForwardLeft;
	default:
		return EGrindDir9::Neutral;
	}
}

const std::vector<EPioneerPoseId>& GetAllPoseIds()
{
	return kAllPoseIds;
}

const char* GetPoseAssetName(EPioneerPoseId Pose)
{
	switch (Pose)
	{
	case EPioneerPoseId::DefaultSit:
		return "VehicleSitIdle";
	case EPioneerPoseId::TPose:
		return "TPose";
	case EPioneerPoseId::SwimmingFwd:
		return "SwimmingFwd";
	case EPioneerPoseId::IdleSwimming:
		return "IdleSwimming";
	case EPioneerPoseId::JumpIdle:
		return "JumpIdle";
	case EPioneerPoseId::JumpIdleFwd:
		return "JumpIdleFwd";
	case EPioneerPoseId::JumpIdleBwd:
		return "JumpIdleBwd";
	case EPioneerPoseId::LeanFwd:
		return "LeanFwd";
	case EPioneerPoseId::LeanBwd:
		return "LeanBwd";
	case EPioneerPoseId::LeanLeft:
		return "LeanLeft";
	case EPioneerPoseId::LeanRight:
		return "LeanRight";
	case EPioneerPoseId::EmoteFingerguns:
		return "Emote_Fingerguns";
	case EPioneerPoseId::EmoteHeart:
		return "Emote_Heart";
	case EPioneerPoseId::EmoteWave:
		return "Emote_Wave";
	case EPioneerPoseId::EmoteThumbsUp:
		return "Emote_ThumbsUp";
	case EPioneerPoseId::EmoteThumbsDown:
		return "Emote_ThumbsDown";
	case EPioneerPoseId::EmoteFacePalm:
		return "Emote_FacePalm";
	case EPioneerPoseId::EmotePoint:
		return "Emote_Point";
	case EPioneerPoseId::EmoteClap:
		return "Clap_01";
	case EPioneerPoseId::SelfieIdle:
		return "Idle_Photomode_Selfie_01";
	case EPioneerPoseId::PhotoDab:
		return "PhotoMode_Dab";
	case EPioneerPoseId::PhotoPraiseTheSun:
		return "PhotoMode_PraiseTheSun";
	case EPioneerPoseId::PhotoJotaro:
		return "PhotoMode_Jotaro";
	case EPioneerPoseId::PhotoKamenRider:
		return "PhotoMode_KamenRider";
	case EPioneerPoseId::PhotoSailorMoon:
		return "PhotoMode_SailorMoonA";
	case EPioneerPoseId::PhotoSlavSquat:
		return "PhotoMode_SlavSquat";
	case EPioneerPoseId::PhotoYamcha:
		return "PhotoMode_YamchaPose";
	case EPioneerPoseId::PhotoFlex:
		return "PhotoMode_ArnoldFlexB";
	case EPioneerPoseId::PhotoCoolStance:
		return "PhotoMode_CoolStanceA";
	case EPioneerPoseId::PhotoFancyStance:
		return "PhotoMode_FancyStanceA";
	case EPioneerPoseId::PhotoProudStance:
		return "PhotoMode_ProudStance";
	case EPioneerPoseId::PhotoShinji:
		return "PhotoMode_Shinji";
	case EPioneerPoseId::PhotoSitCrosslegged:
		return "PhotoMode_SitCrosslegged";
	case EPioneerPoseId::PhotoSitRelaxed:
		return "PhotoMode_SitRelaxed";
	case EPioneerPoseId::PhotoWeCanDoIt:
		return "PhotoMode_WeCanDoIt";
	case EPioneerPoseId::PhotoKoreanHeart:
		return "PhotoMode_KoreanHeart";
	case EPioneerPoseId::PhotoParry:
		return "PhotoMode_Parry";
	case EPioneerPoseId::HypertubeIdle:
		return "HypertubeIdle_01";
	case EPioneerPoseId::ParachuteIdle:
		return "ParachuteIdle_01";
	case EPioneerPoseId::HoverPackFlying:
		return "HoverPackFlying_01";
	case EPioneerPoseId::ZiplineHang:
		return "ZiplineAttachedIdle_01";
	case EPioneerPoseId::CrouchSlide:
		return "CrouchSlide_01";
	default:
		return "VehicleSitIdle";
	}
}

const char* GetPoseIdName(EPioneerPoseId Pose)
{
	switch (Pose)
	{
	case EPioneerPoseId::DefaultSit:
		return "DefaultSit";
	case EPioneerPoseId::TPose:
		return "TPose";
	case EPioneerPoseId::SwimmingFwd:
		return "SwimmingFwd";
	case EPioneerPoseId::IdleSwimming:
		return "IdleSwimming";
	case EPioneerPoseId::JumpIdle:
		return "JumpIdle";
	case EPioneerPoseId::JumpIdleFwd:
		return "JumpIdleFwd";
	case EPioneerPoseId::JumpIdleBwd:
		return "JumpIdleBwd";
	case EPioneerPoseId::LeanFwd:
		return "LeanFwd";
	case EPioneerPoseId::LeanBwd:
		return "LeanBwd";
	case EPioneerPoseId::LeanLeft:
		return "LeanLeft";
	case EPioneerPoseId::LeanRight:
		return "LeanRight";
	case EPioneerPoseId::EmoteFingerguns:
		return "EmoteFingerguns";
	case EPioneerPoseId::EmoteHeart:
		return "EmoteHeart";
	case EPioneerPoseId::EmoteWave:
		return "EmoteWave";
	case EPioneerPoseId::EmoteThumbsUp:
		return "EmoteThumbsUp";
	case EPioneerPoseId::EmoteThumbsDown:
		return "EmoteThumbsDown";
	case EPioneerPoseId::EmoteFacePalm:
		return "EmoteFacePalm";
	case EPioneerPoseId::EmotePoint:
		return "EmotePoint";
	case EPioneerPoseId::EmoteClap:
		return "EmoteClap";
	case EPioneerPoseId::SelfieIdle:
		return "SelfieIdle";
	case EPioneerPoseId::PhotoDab:
		return "PhotoDab";
	case EPioneerPoseId::PhotoPraiseTheSun:
		return "PhotoPraiseTheSun";
	case EPioneerPoseId::PhotoJotaro:
		return "PhotoJotaro";
	case EPioneerPoseId::PhotoKamenRider:
		return "PhotoKamenRider";
	case EPioneerPoseId::PhotoSailorMoon:
		return "PhotoSailorMoon";
	case EPioneerPoseId::PhotoSlavSquat:
		return "PhotoSlavSquat";
	case EPioneerPoseId::PhotoYamcha:
		return "PhotoYamcha";
	case EPioneerPoseId::PhotoFlex:
		return "PhotoFlex";
	case EPioneerPoseId::PhotoCoolStance:
		return "PhotoCoolStance";
	case EPioneerPoseId::PhotoFancyStance:
		return "PhotoFancyStance";
	case EPioneerPoseId::PhotoProudStance:
		return "PhotoProudStance";
	case EPioneerPoseId::PhotoShinji:
		return "PhotoShinji";
	case EPioneerPoseId::PhotoSitCrosslegged:
		return "PhotoSitCrosslegged";
	case EPioneerPoseId::PhotoSitRelaxed:
		return "PhotoSitRelaxed";
	case EPioneerPoseId::PhotoWeCanDoIt:
		return "PhotoWeCanDoIt";
	case EPioneerPoseId::PhotoKoreanHeart:
		return "PhotoKoreanHeart";
	case EPioneerPoseId::PhotoParry:
		return "PhotoParry";
	case EPioneerPoseId::HypertubeIdle:
		return "HypertubeIdle";
	case EPioneerPoseId::ParachuteIdle:
		return "ParachuteIdle";
	case EPioneerPoseId::HoverPackFlying:
		return "HoverPackFlying";
	case EPioneerPoseId::ZiplineHang:
		return "ZiplineHang";
	case EPioneerPoseId::CrouchSlide:
		return "CrouchSlide";
	default:
		return "DefaultSit";
	}
}

const char* GetPoseDisplayLabel(EPioneerPoseId Pose)
{
	switch (Pose)
	{
	case EPioneerPoseId::DefaultSit:
		return "Default Sit";
	case EPioneerPoseId::TPose:
		return "T-Pose (Christ Air)";
	case EPioneerPoseId::SwimmingFwd:
		return "Swimming Forward (Superman)";
	case EPioneerPoseId::IdleSwimming:
		return "Idle Swimming";
	case EPioneerPoseId::JumpIdle:
		return "Jump Idle";
	case EPioneerPoseId::JumpIdleFwd:
		return "Jump Lean Forward";
	case EPioneerPoseId::JumpIdleBwd:
		return "Jump Lean Back";
	case EPioneerPoseId::LeanFwd:
		return "Lean Forward";
	case EPioneerPoseId::LeanBwd:
		return "Lean Back";
	case EPioneerPoseId::LeanLeft:
		return "Lean Left";
	case EPioneerPoseId::LeanRight:
		return "Lean Right";
	case EPioneerPoseId::EmoteFingerguns:
		return "Emote: Finger Guns";
	case EPioneerPoseId::EmoteHeart:
		return "Emote: Heart Hands";
	case EPioneerPoseId::EmoteWave:
		return "Emote: Wave";
	case EPioneerPoseId::EmoteThumbsUp:
		return "Emote: Thumbs Up";
	case EPioneerPoseId::EmoteThumbsDown:
		return "Emote: Thumbs Down";
	case EPioneerPoseId::EmoteFacePalm:
		return "Emote: Facepalm";
	case EPioneerPoseId::EmotePoint:
		return "Emote: Point";
	case EPioneerPoseId::EmoteClap:
		return "Emote: Clap";
	case EPioneerPoseId::SelfieIdle:
		return "Photomode: Selfie";
	case EPioneerPoseId::PhotoDab:
		return "Photomode: Dab";
	case EPioneerPoseId::PhotoPraiseTheSun:
		return "Photomode: Praise the Sun";
	case EPioneerPoseId::PhotoJotaro:
		return "Photomode: Jotaro";
	case EPioneerPoseId::PhotoKamenRider:
		return "Photomode: Kamen Rider";
	case EPioneerPoseId::PhotoSailorMoon:
		return "Photomode: Sailor Moon";
	case EPioneerPoseId::PhotoSlavSquat:
		return "Photomode: Slav Squat";
	case EPioneerPoseId::PhotoYamcha:
		return "Photomode: Yamcha";
	case EPioneerPoseId::PhotoFlex:
		return "Photomode: Arnold Flex";
	case EPioneerPoseId::PhotoCoolStance:
		return "Photomode: Cool Stance";
	case EPioneerPoseId::PhotoFancyStance:
		return "Photomode: Fancy Stance";
	case EPioneerPoseId::PhotoProudStance:
		return "Photomode: Proud Stance";
	case EPioneerPoseId::PhotoShinji:
		return "Photomode: Shinji Chair";
	case EPioneerPoseId::PhotoSitCrosslegged:
		return "Photomode: Sit Cross-Legged";
	case EPioneerPoseId::PhotoSitRelaxed:
		return "Photomode: Sit Relaxed";
	case EPioneerPoseId::PhotoWeCanDoIt:
		return "Photomode: We Can Do It";
	case EPioneerPoseId::PhotoKoreanHeart:
		return "Photomode: Korean Heart";
	case EPioneerPoseId::PhotoParry:
		return "Photomode: Parry";
	case EPioneerPoseId::HypertubeIdle:
		return "Action: Hypertube Super";
	case EPioneerPoseId::ParachuteIdle:
		return "Action: Parachute Glide";
	case EPioneerPoseId::HoverPackFlying:
		return "Action: Hover Pack";
	case EPioneerPoseId::ZiplineHang:
		return "Action: Zipline Hang";
	case EPioneerPoseId::CrouchSlide:
		return "Action: Power Slide";
	default:
		return "Default Sit";
	}
}

bool ParsePoseId(const std::string& Str, EPioneerPoseId& OutPose)
{
	const std::string Lower = ToLowerAsciiLocal(Str);
	for (EPioneerPoseId P : kAllPoseIds)
	{
		if (ToLowerAsciiLocal(GetPoseIdName(P)) == Lower || ToLowerAsciiLocal(GetPoseAssetName(P)) == Lower)
		{
			OutPose = P;
			return true;
		}
	}
	return false;
}

const char* GetMouseDir8Name(EMouseDir8 Dir)
{
	switch (Dir)
	{
	case EMouseDir8::Neutral:
		return "Neutral";
	case EMouseDir8::N:
		return "N";
	case EMouseDir8::NE:
		return "NE";
	case EMouseDir8::E:
		return "E";
	case EMouseDir8::SE:
		return "SE";
	case EMouseDir8::S:
		return "S";
	case EMouseDir8::SW:
		return "SW";
	case EMouseDir8::W:
		return "W";
	case EMouseDir8::NW:
		return "NW";
	default:
		return "Neutral";
	}
}

bool ParseMouseDir8(const std::string& Str, EMouseDir8& OutDir)
{
	const std::string Lower = ToLowerAsciiLocal(Str);
	for (int i = 0; i <= 8; ++i)
	{
		const EMouseDir8 D = static_cast<EMouseDir8>(i);
		if (ToLowerAsciiLocal(GetMouseDir8Name(D)) == Lower)
		{
			OutDir = D;
			return true;
		}
	}
	return false;
}

const char* GetGrindDir9Name(EGrindDir9 Dir)
{
	switch (Dir)
	{
	case EGrindDir9::Neutral:
		return "Neutral";
	case EGrindDir9::Forward:
		return "Forward";
	case EGrindDir9::Backward:
		return "Backward";
	case EGrindDir9::Left:
		return "Left";
	case EGrindDir9::Right:
		return "Right";
	case EGrindDir9::ForwardLeft:
		return "ForwardLeft";
	case EGrindDir9::ForwardRight:
		return "ForwardRight";
	case EGrindDir9::BackwardLeft:
		return "BackwardLeft";
	case EGrindDir9::BackwardRight:
		return "BackwardRight";
	default:
		return "Neutral";
	}
}

bool ParseGrindDir9(const std::string& Str, EGrindDir9& OutDir)
{
	const std::string Lower = ToLowerAsciiLocal(Str);
	for (int i = 0; i <= 8; ++i)
	{
		const EGrindDir9 D = static_cast<EGrindDir9>(i);
		if (ToLowerAsciiLocal(GetGrindDir9Name(D)) == Lower)
		{
			OutDir = D;
			return true;
		}
	}
	return false;
}

const char* GetSurfaceKindName(EGrindSurfaceKind Kind)
{
	switch (Kind)
	{
	case EGrindSurfaceKind::None:
		return "None";
	case EGrindSurfaceKind::RailroadTrack:
		return "RailroadTrack";
	case EGrindSurfaceKind::Pipeline:
		return "Pipeline";
	case EGrindSurfaceKind::Hypertube:
		return "Hypertube";
	case EGrindSurfaceKind::ConveyorBelt:
		return "ConveyorBelt";
	case EGrindSurfaceKind::Beam:
		return "Beam";
	default:
		return "None";
	}
}

bool ParseSurfaceKind(const std::string& Str, EGrindSurfaceKind& OutKind)
{
	const std::string Lower = ToLowerAsciiLocal(Str);
	for (int i = 0; i <= 5; ++i)
	{
		const EGrindSurfaceKind K = static_cast<EGrindSurfaceKind>(i);
		if (ToLowerAsciiLocal(GetSurfaceKindName(K)) == Lower)
		{
			OutKind = K;
			return true;
		}
	}
	return false;
}

void AccumulateMouseGrabOffset(double& InOutX, double& InOutY, double DeltaX, double DeltaY, double MaxRadius)
{
	if (!std::isfinite(InOutX))
	{
		InOutX = 0.0;
	}
	if (!std::isfinite(InOutY))
	{
		InOutY = 0.0;
	}
	if (!std::isfinite(DeltaX) || !std::isfinite(DeltaY))
	{
		return;
	}
	InOutX += DeltaX;
	InOutY += DeltaY;
	if (std::isfinite(MaxRadius) && MaxRadius > 0.0)
	{
		const double Len = std::hypot(InOutX, InOutY);
		if (Len > MaxRadius)
		{
			const double Scale = MaxRadius / Len;
			InOutX *= Scale;
			InOutY *= Scale;
		}
	}
}

EMouseDir8 ClassifyMouseGrabDirection(double AccumX, double AccumY, double Deadzone)
{
	if (!std::isfinite(AccumX) || !std::isfinite(AccumY) || !std::isfinite(Deadzone))
	{
		return EMouseDir8::Neutral;
	}
	const double DistSq = AccumX * AccumX + AccumY * AccumY;
	if (DistSq < Deadzone * Deadzone)
	{
		return EMouseDir8::Neutral;
	}

	// atan2(Y, X): 0 deg = +X (East/Right), 90 deg = +Y (North/Up)
	double AngleDeg = std::atan2(AccumY, AccumX) * kRadToDeg;
	if (AngleDeg < 0.0)
	{
		AngleDeg += 360.0;
	}

	// Shift by 22.5 deg into 8 equal 45-deg sectors starting at East (0) going CCW:
	// 0: E, 1: NE, 2: N, 3: NW, 4: W, 5: SW, 6: S, 7: SE
	const int32_t Sector = static_cast<int32_t>(std::floor((AngleDeg + 22.5) / 45.0)) & 7;
	switch (Sector)
	{
	case 0:
		return EMouseDir8::E;
	case 1:
		return EMouseDir8::NE;
	case 2:
		return EMouseDir8::N;
	case 3:
		return EMouseDir8::NW;
	case 4:
		return EMouseDir8::W;
	case 5:
		return EMouseDir8::SW;
	case 6:
		return EMouseDir8::S;
	case 7:
		return EMouseDir8::SE;
	default:
		return EMouseDir8::Neutral;
	}
}

EGrindDir9 ClassifyGrindDirection(double Throttle, double Brake, double Steer)
{
	const double Fwd = (std::isfinite(Throttle) ? Throttle : 0.0) - (std::isfinite(Brake) ? Brake : 0.0);
	const double Turn = std::isfinite(Steer) ? Steer : 0.0;

	if (Fwd > 0.35 && Turn < -0.35)
	{
		return EGrindDir9::ForwardLeft;
	}
	if (Fwd > 0.35 && Turn > 0.35)
	{
		return EGrindDir9::ForwardRight;
	}
	if (Fwd < -0.35 && Turn < -0.35)
	{
		return EGrindDir9::BackwardLeft;
	}
	if (Fwd < -0.35 && Turn > 0.35)
	{
		return EGrindDir9::BackwardRight;
	}
	if (Turn < -0.35)
	{
		return EGrindDir9::Left;
	}
	if (Turn > 0.35)
	{
		return EGrindDir9::Right;
	}
	if (Fwd > 0.35)
	{
		return EGrindDir9::Forward;
	}
	if (Fwd < -0.35)
	{
		return EGrindDir9::Backward;
	}
	return EGrindDir9::Neutral;
}

void ResetRevertCircleGesture(FSledRevertGestureState& State)
{
	State = FSledRevertGestureState{};
}

void DecayRevertCircleGesture(FSledRevertGestureState& State, double Dt)
{
	if (!std::isfinite(Dt) || Dt <= 0.0)
	{
		return;
	}
	State.IdleSec += Dt;
	if (State.IdleSec > 0.55)
	{
		ResetRevertCircleGesture(State);
	}
	else if (State.IdleSec > 0.25)
	{
		const double Factor = std::exp(-6.0 * Dt);
		State.SignedSweepRad *= Factor;
		State.PathLength *= Factor;
	}
}

int8_t AccumulateRevertCircleGesture(FSledRevertGestureState& State, double DeltaX, double DeltaY)
{
	if (!std::isfinite(DeltaX) || !std::isfinite(DeltaY))
	{
		return 0;
	}
	const double StepLen = std::hypot(DeltaX, DeltaY);
	if (StepLen < 1.5)
	{
		return 0;
	}
	const double Angle = std::atan2(DeltaY, DeltaX);
	if (!State.bHasPrevDir)
	{
		State.bHasPrevDir = true;
		State.PrevAngleRad = Angle;
		State.IdleSec = 0.0;
		return 0;
	}

	double dTheta = Angle - State.PrevAngleRad;
	while (dTheta <= -kPi)
	{
		dTheta += 2.0 * kPi;
	}
	while (dTheta > kPi)
	{
		dTheta -= 2.0 * kPi;
	}

	// Reject sharp 180-deg zig-zag backtracks while allowing smooth direction flips.
	if (std::fabs(dTheta) > 2.2)
	{
		State.PrevAngleRad = Angle;
		State.SignedSweepRad *= 0.35;
		State.IdleSec = 0.0;
		return 0;
	}

	if (State.SignedSweepRad * dTheta < 0.0 && std::fabs(dTheta) > 0.25)
	{
		State.SignedSweepRad *= 0.45;
		State.PathLength *= 0.45;
	}

	State.SignedSweepRad += dTheta;
	State.PathLength += StepLen;
	State.IdleSec = 0.0;
	State.PrevAngleRad = Angle;

	if (std::fabs(State.SignedSweepRad) >= 4.2 && State.PathLength >= 28.0)
	{
		const int8_t Dir = (State.SignedSweepRad > 0.0) ? -1 : 1;
		ResetRevertCircleGesture(State);
		return Dir;
	}
	return 0;
}

} // namespace CupSled::Core
