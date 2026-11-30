#include "UI/SCupSledLiveEditor.h"
#include "CupSledLog.h"
#include "CupSledSubsystem.h"

#if !UE_SERVER && CUPSLED_ENABLE_LIVE_EDITOR
#include "Core/SledHudConfig.h"
#include "Core/SledKeybinds.h"
#include "Core/SledProfileJson.h"
#include "Core/SledTrickCatalog.h"
#include "Core/SledTricksitLandmark.h"
#include "Engine/CupSledRespawnPointBuildable.h"
#include "Engine/CupSledTricksitCamBuildable.h"
#include "Framework/Application/SlateApplication.h"
#include "HAL/PlatformTime.h"
#include "Input/Reply.h"
#include "InputCoreTypes.h"
#include "Styling/CoreStyle.h"
#include "Styling/SlateTypes.h"
#include "UI/CupSledUiColors.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SComboBox.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Input/SMultiLineEditableTextBox.h"
#include "Widgets/Input/SSpinBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SWidgetSwitcher.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

namespace
{
const FLinearColor kBgOuterBorder = CupSled::UI::Srgb01ToLinear(0.02, 0.025, 0.035, 0.96f);
const FLinearColor kBgPanel = CupSled::UI::Srgb01ToLinear(0.055, 0.062, 0.078, 0.94f);
const FLinearColor kBgSection = CupSled::UI::Srgb01ToLinear(0.09, 0.105, 0.135, 0.95f);
const FLinearColor kBgCard = CupSled::UI::Srgb01ToLinear(0.08, 0.09, 0.115, 0.95f);
const FLinearColor kAccentAmber = CupSled::UI::Srgb01ToLinear(0.98, 0.58, 0.14, 1.0f);
const FLinearColor kBtnActive = CupSled::UI::Srgb01ToLinear(0.88, 0.45, 0.08, 1.0f);
const FLinearColor kBtnInactive = CupSled::UI::Srgb01ToLinear(0.18, 0.21, 0.27, 1.0f);
const FLinearColor kBtnGreen = CupSled::UI::Srgb01ToLinear(0.14, 0.52, 0.26, 1.0f);
const FLinearColor kBtnRed = CupSled::UI::Srgb01ToLinear(0.62, 0.16, 0.16, 1.0f);
const FLinearColor kTextPrimary = CupSled::UI::Srgb01ToLinear(0.96, 0.97, 0.99, 1.0f);
const FLinearColor kTextMuted = CupSled::UI::Srgb01ToLinear(0.70, 0.75, 0.84, 1.0f);

struct FTabDef
{
	uint8 Index;
	const TCHAR* Label;
};

const FTabDef kPlayerTabs[3] = {{9, TEXT("Help & Controls")}, {5, TEXT("UI & Audio")}, {6, TEXT("Keybinds")}};

const FTabDef kDevTabsRow1[4] = {
    {0, TEXT("Feel & Tuning")}, {1, TEXT("Cart Flips")}, {2, TEXT("Air Grabs")}, {3, TEXT("Grinds & Mods")}};

const FTabDef kDevTabsRow2[3] = {{4, TEXT("Body Flips")}, {7, TEXT("Export / Profile")}, {8, TEXT("Notes")}};

struct FDirSlotMeta
{
	CupSled::Core::EMouseDir8 Dir;
	const TCHAR* ShortLabel;
};

const FDirSlotMeta kCompassGridOrder[9] = {
    {CupSled::Core::EMouseDir8::NW, TEXT("NW")},       {CupSled::Core::EMouseDir8::N, TEXT("N")},
    {CupSled::Core::EMouseDir8::NE, TEXT("NE")},       {CupSled::Core::EMouseDir8::W, TEXT("W")},
    {CupSled::Core::EMouseDir8::Neutral, TEXT("CTR")}, {CupSled::Core::EMouseDir8::E, TEXT("E")},
    {CupSled::Core::EMouseDir8::SW, TEXT("SW")},       {CupSled::Core::EMouseDir8::S, TEXT("S")},
    {CupSled::Core::EMouseDir8::SE, TEXT("SE")}};

struct FGrindSlotMeta
{
	CupSled::Core::EGrindDir9 Dir;
	const TCHAR* ShortLabel;
};

const FGrindSlotMeta kGrindGridOrder[9] = {
    {CupSled::Core::EGrindDir9::ForwardLeft, TEXT("NW")},  {CupSled::Core::EGrindDir9::Forward, TEXT("N")},
    {CupSled::Core::EGrindDir9::ForwardRight, TEXT("NE")}, {CupSled::Core::EGrindDir9::Left, TEXT("W")},
    {CupSled::Core::EGrindDir9::Neutral, TEXT("CTR")},     {CupSled::Core::EGrindDir9::Right, TEXT("E")},
    {CupSled::Core::EGrindDir9::BackwardLeft, TEXT("SW")}, {CupSled::Core::EGrindDir9::Backward, TEXT("S")},
    {CupSled::Core::EGrindDir9::BackwardRight, TEXT("SE")}};

const CupSled::Core::EGrindSurfaceKind kSurfaceOrder[5] = {
    CupSled::Core::EGrindSurfaceKind::Pipeline, CupSled::Core::EGrindSurfaceKind::Beam,
    CupSled::Core::EGrindSurfaceKind::RailroadTrack, CupSled::Core::EGrindSurfaceKind::Hypertube,
    CupSled::Core::EGrindSurfaceKind::ConveyorBelt};

struct FKeybindSlotInfo
{
	const TCHAR* Label;
	const TCHAR* Tooltip;
};

const FKeybindSlotInfo kKeybindSlots[19] = {
    {TEXT("Push Forward / Tuck"),
     TEXT(
         "Skate forward on flat ground and tuck downhill for speed; also pitches forward when holding Space in the air.")},
    {TEXT("Brake / Reverse"),
     TEXT(
         "Slow down hard with a snowplow edge on slopes, reverse from a stop, or pitch backflip when holding Space in the air.")},
    {TEXT("Steer / Carve Left"), TEXT("Lean onto your left blade to carve smoothly left.")},
    {TEXT("Steer / Carve Right"), TEXT("Lean onto your right blade to carve smoothly right.")},
    {TEXT("Air Spin Left (180/360)"), TEXT("Flat helicopter spin left while holding Space in the air.")},
    {TEXT("Air Spin Right (180/360)"), TEXT("Flat helicopter spin right while holding Space in the air.")},
    {TEXT("Jump (Ollie) / Air Spin Hold"),
     TEXT("Tap on ground or rails to jump! Hold in the air with W/S/A/D to spin and flip your body.")},
    {TEXT("Body Roll (Barrel Roll)"),
     TEXT(
         "Hold in mid-air (default F) to spin a clean sideways barrel roll (only while riding, zero conflict with Dismantle).")},
    {TEXT("Cart Flips (Air) / Revert (Ground Circle)"),
     TEXT(
         "In air: hold + move mouse to flip the sled (release to Catch). On ground: hold + swirl mouse in a circle to spin 180 deg into Switch / Regular.")},
    {TEXT("Air Grabs (+ Mouse Dir)"),
     TEXT("Hold (default RMB, no click needed) + move mouse to strike Pioneer air grab poses!")},
    {TEXT("Grind Rails (+ Mouse Dir)"),
     TEXT(
         "Hold (default Ctrl, no click needed) near pipes/beams/rails/tubes/belts to lock on and pick a grind stance.")},
    {TEXT("Lean Forward / Pump / Vert Exit"),
     TEXT(
         "Hold (default Shift) to pump/speed up downhill, stick/stomp small humps, or exit quarter pipes onto the top deck. Tapping Space cancels stomp-down until landing!")},
    {TEXT("Camera Orbit (+ Mouse)"), TEXT("Hold + move mouse anytime to orbit the camera around the cart.")},
    {TEXT("Open / Close Live Editor"), TEXT("Show or hide this tuning & trick dashboard anytime in-game.")},
    {TEXT("Toggle Controls & Hints Overlay"),
     TEXT("Show or hide the bottom-left dynamic controls / hints box while sledding (F6 by default).")},
    {TEXT("Enter / Exit Sled (Toggle)"),
     TEXT(
         "E by default: pulls your Factory Cart straight from hands or inventory to sled immediately (unless aiming at an interactable); press again to dismount and return to inventory.")},
    {TEXT("Reset (Tap CP / Hold Summit)"),
     TEXT(
         "R by default (only resets): tap to warp to last checkpoint; hold 0.55s to warp to the Summit Start. (/top & /respawn also work in chat)")},
    {TEXT("Tag / Untag Rail or Ledge (On Foot)"),
     TEXT(
         "On foot: press (default Z) while aiming at a Beam, Foundation, Ramp, Wall, or Barrier edge to toggle grindable on/off without changing paint or custom colors.")},
    {TEXT("Tag / Block Quarter-Pipe Vert (On Foot)"),
     TEXT(
         "On foot: press (default G) while aiming at a Beam, Pillar, Ramp, Wall, or QuarterPipe to cycle Auto / Force Vert / Block Vert without changing colors.")}};

std::string* GetKeybindStringPtr(CupSled::Core::FSledKeybindConfig& Kb, uint8 SlotIdx)
{
	switch (SlotIdx)
	{
	case 1:
		return &Kb.ThrottleFwd;
	case 2:
		return &Kb.BrakeBack;
	case 3:
		return &Kb.SteerLeft;
	case 4:
		return &Kb.SteerRight;
	case 5:
		return &Kb.AirYawLeft;
	case 6:
		return &Kb.AirYawRight;
	case 7:
		return &Kb.Ollie;
	case 8:
		return &Kb.BarrelRoll;
	case 9:
		return &Kb.FlipTrickModifier;
	case 10:
		return &Kb.GrabModifier;
	case 11:
		return &Kb.GrindReady;
	case 12:
		return &Kb.LeanForward;
	case 13:
		return &Kb.CameraOrbit;
	case 14:
		return &Kb.ToggleEditor;
	case 15:
		return &Kb.ToggleControlsHints;
	case 16:
		return &Kb.QuickMountSled;
	case 17:
		return &Kb.QuickRespawn;
	case 18:
		return &Kb.ToggleGrindTag;
	case 19:
		return &Kb.ToggleVertTag;
	default:
		return nullptr;
	}
}

FText FormatKeyDisplayName(const std::string& KeyStr)
{
	if (KeyStr.empty())
	{
		return INVTEXT("<Unset>");
	}
	const FKey K(FName(UTF8_TO_TCHAR(KeyStr.c_str())));
	if (K.IsValid())
	{
		return K.GetDisplayName();
	}
	return FText::FromString(UTF8_TO_TCHAR(KeyStr.c_str()));
}

std::string* GetFlipNamePtr(CupSled::Core::FFlipTrickConfig& Cfg, int32 Idx)
{
	switch (Idx)
	{
	case 0:
		return &Cfg.FrontflipName;
	case 1:
		return &Cfg.BackflipName;
	case 2:
		return &Cfg.BarrelRollName;
	case 3:
		return &Cfg.Spin180Name;
	case 4:
		return &Cfg.Spin360Name;
	case 5:
		return &Cfg.Spin540Name;
	case 6:
		return &Cfg.Spin720PlusName;
	default:
		return nullptr;
	}
}

int32* GetFlipPointsPtr(CupSled::Core::FFlipTrickConfig& Cfg, int32 Idx)
{
	switch (Idx)
	{
	case 0:
		return &Cfg.FrontflipPoints;
	case 1:
		return &Cfg.BackflipPoints;
	case 2:
		return &Cfg.BarrelRollPoints;
	case 3:
		return &Cfg.Spin180Points;
	case 4:
		return &Cfg.Spin360Points;
	case 5:
		return &Cfg.Spin540Points;
	case 6:
		return &Cfg.Spin720PlusPoints;
	default:
		return nullptr;
	}
}

const TCHAR* kFlipLabels[7] = {TEXT("Frontflip (Space + W)"),     TEXT("Backflip (Space + S)"),
                               TEXT("Barrel Roll (Hold F)"),      TEXT("Spin 180 (Space + Yaw)"),
                               TEXT("Spin 360 (Space + Yaw x2)"), TEXT("Spin 540 (Space + Yaw x3)"),
                               TEXT("Spin 720+ (Space + Yaw x4)")};
} // namespace

void SCupSledLiveEditor::Construct(const FArguments& InArgs)
{
	OwnerSubsystem = InArgs._Subsystem;
	ActiveTab = IsDevUnlocked() ? EEditorTab::FeelTuning : EEditorTab::Help;
	SetVisibility(EVisibility::SelfHitTestInvisible);

	PoseOptions.Empty();
	for (CupSled::Core::EPioneerPoseId P : CupSled::Core::GetAllPoseIds())
	{
		PoseOptions.Add(MakeShared<uint8>(static_cast<uint8>(P)));
	}

	TSharedRef<SBorder> Drawer = SNew(SBorder)
		.Visibility(EVisibility::Visible)
		.BorderImage(FCoreStyle::Get().GetBrush("GenericWhiteBox"))
		.BorderBackgroundColor(kBgOuterBorder)
		.Padding(FMargin(2.0f))
		[
			SNew(SBorder)
			.BorderImage(FCoreStyle::Get().GetBrush("GenericWhiteBox"))
			.BorderBackgroundColor(kBgPanel)
			.Padding(FMargin(10.0f))
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(FMargin(0.0f, 0.0f, 0.0f, 6.0f))
				[
					BuildHeaderWidget()
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(FMargin(0.0f, 0.0f, 0.0f, 6.0f))
				[
					BuildTabBarWidget()
				]
				+ SVerticalBox::Slot()
				.FillHeight(1.0f)
				[
					SNew(SBorder)
					.BorderImage(FCoreStyle::Get().GetBrush("GenericWhiteBox"))
					.BorderBackgroundColor(CupSled::UI::Srgb01ToLinear(0.03, 0.035, 0.045, 0.9f))
					.Padding(FMargin(6.0f))
					[
						SNew(SWidgetSwitcher)
						.WidgetIndex_Lambda([this]()
						{
							if (!IsDevUnlocked() &&
								ActiveTab != EEditorTab::Help &&
								ActiveTab != EEditorTab::HudAudio &&
								ActiveTab != EEditorTab::Keybinds)
							{
								return static_cast<int32>(EEditorTab::Help);
							}
							return static_cast<int32>(ActiveTab);
						})
						+ SWidgetSwitcher::Slot() [ BuildFeelTuningTab() ]
						+ SWidgetSwitcher::Slot() [ BuildCartFlipsTab() ]
						+ SWidgetSwitcher::Slot() [ BuildAirGrabsTab() ]
						+ SWidgetSwitcher::Slot() [ BuildGrindsModsTab() ]
						+ SWidgetSwitcher::Slot() [ BuildBodyFlipsTab() ]
						+ SWidgetSwitcher::Slot() [ BuildHudAudioTab() ]
						+ SWidgetSwitcher::Slot() [ BuildKeybindsTab() ]
						+ SWidgetSwitcher::Slot() [ BuildExportProfileTab() ]
						+ SWidgetSwitcher::Slot() [ BuildNotesTab() ]
						+ SWidgetSwitcher::Slot() [ BuildHelpTab() ]
					]
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(FMargin(0.0f, 6.0f, 0.0f, 0.0f))
				[
					BuildFooterWidget()
				]
			]
		];

	DrawerWidget = Drawer;

	ChildSlot
	[
		SNew(SOverlay)
		+ SOverlay::Slot()
		.HAlign(HAlign_Right)
		.VAlign(VAlign_Fill)
		.Padding(FMargin(0.0f, 18.0f, 16.0f, 18.0f))
		[
			SNew(SBox)
			.WidthOverride(560.0f)
			[
				Drawer
			]
		]
	];

	SyncDynamicWidgets();
}

bool SCupSledLiveEditor::IsDevUnlocked() const
{
	const UCupSledSubsystem* Sub = OwnerSubsystem.Get();
	return IsValid(Sub) && Sub->IsDevMenuUnlocked();
}

void SCupSledLiveEditor::HandleTitleClick()
{
	if (IsDevUnlocked())
	{
		return;
	}
	const double NowSec = FPlatformTime::Seconds();
	if ((NowSec - LastTitleUnlockClickTimeSec) > 3.0)
	{
		TitleUnlockClickCount = 0;
	}
	LastTitleUnlockClickTimeSec = NowSec;
	++TitleUnlockClickCount;

	if (TitleUnlockClickCount >= 5)
	{
		TitleUnlockClickCount = 0;
		bShowDevPasswordPrompt = true;
		SetStatusMessage(TEXT("Enter passcode."));
		if (DevPasswordBox.IsValid() && FSlateApplication::IsInitialized())
		{
			FSlateApplication::Get().SetKeyboardFocus(DevPasswordBox);
		}
	}
}

void SCupSledLiveEditor::SubmitDevPasscode(const FString& Candidate)
{
	if (DevPasswordBox.IsValid())
	{
		DevPasswordBox->SetText(FText::GetEmpty());
	}
	UCupSledSubsystem* Sub = OwnerSubsystem.Get();
	if (!IsValid(Sub))
	{
		return;
	}
	if (Sub->TryUnlockDevMenu(Candidate))
	{
		bShowDevPasswordPrompt = false;
		SyncDynamicWidgets();
		SetStatusMessage(TEXT("Developer menu unlocked."));
		if (FSlateApplication::IsInitialized())
		{
			FSlateApplication::Get().SetAllUserFocusToGameViewport();
		}
	}
	else
	{
		SetStatusMessage(TEXT("Invalid passcode."), true);
	}
}

bool SCupSledLiveEditor::IsDrawerHovered() const
{
	return DrawerWidget.IsValid() && DrawerWidget->IsHovered();
}

void SCupSledLiveEditor::SetStatusMessage(const FString& Msg, bool bIsError)
{
	StatusMessage = Msg;
	bStatusIsError = bIsError;
}

void SCupSledLiveEditor::NotifyTrickOrProfileEdited()
{
	if (UCupSledSubsystem* Sub = OwnerSubsystem.Get(); IsValid(Sub))
	{
		Sub->NotifyProfileModified();
	}
}

CupSled::Core::FGrabTrickDef* SCupSledLiveEditor::GetSelectedGrab() const
{
	if (UCupSledSubsystem* Sub = OwnerSubsystem.Get(); IsValid(Sub))
	{
		return CupSled::Core::FindMutableGrabTrickById(Sub->GetMutableProfile().Tricks, SelectedGrabId);
	}
	return nullptr;
}

CupSled::Core::FGrindTrickDef* SCupSledLiveEditor::GetSelectedGrind() const
{
	if (UCupSledSubsystem* Sub = OwnerSubsystem.Get(); IsValid(Sub))
	{
		return CupSled::Core::FindMutableGrindTrickById(Sub->GetMutableProfile().Tricks, SelectedGrindId);
	}
	return nullptr;
}

CupSled::Core::FCartFlipTrickDef* SCupSledLiveEditor::GetSelectedCartFlip() const
{
	if (UCupSledSubsystem* Sub = OwnerSubsystem.Get(); IsValid(Sub))
	{
		return CupSled::Core::FindMutableCartFlipTrickById(Sub->GetMutableProfile().Tricks, SelectedCartFlipId);
	}
	return nullptr;
}

TSharedPtr<uint8> SCupSledLiveEditor::FindPoseOption(uint8 PoseVal) const
{
	for (const TSharedPtr<uint8>& Opt : PoseOptions)
	{
		if (Opt.IsValid() && *Opt == PoseVal)
		{
			return Opt;
		}
	}
	return PoseOptions.Num() > 0 ? PoseOptions[0] : nullptr;
}

FString SCupSledLiveEditor::GetSelectedPoseLabel(uint8 TabKind) const
{
	CupSled::Core::EPioneerPoseId Pose = CupSled::Core::EPioneerPoseId::DefaultSit;
	if (TabKind == 0)
	{
		if (const auto* G = GetSelectedGrab())
		{
			Pose = G->Visual.Pose;
		}
	}
	else if (TabKind == 1)
	{
		if (const auto* G = GetSelectedGrind())
		{
			Pose = G->Visual.Pose;
		}
	}
	else
	{
		if (const auto* C = GetSelectedCartFlip())
		{
			Pose = C->Pose;
		}
	}
	return FString(UTF8_TO_TCHAR(CupSled::Core::GetPoseDisplayLabel(Pose)));
}

void SCupSledLiveEditor::StepPoseSelection(uint8 TabKind, int32 Delta)
{
	const auto& AllPoses = CupSled::Core::GetAllPoseIds();
	const int32 Count = static_cast<int32>(AllPoses.size());
	if (Count <= 0)
	{
		return;
	}

	CupSled::Core::EPioneerPoseId* PosePtr = nullptr;
	if (TabKind == 0)
	{
		if (auto* G = GetSelectedGrab())
		{
			PosePtr = &G->Visual.Pose;
		}
	}
	else if (TabKind == 1)
	{
		if (auto* G = GetSelectedGrind())
		{
			PosePtr = &G->Visual.Pose;
		}
	}
	else
	{
		if (auto* C = GetSelectedCartFlip())
		{
			PosePtr = &C->Pose;
		}
	}
	if (!PosePtr)
	{
		return;
	}

	int32 CurIdx = 0;
	for (int32 i = 0; i < Count; ++i)
	{
		if (AllPoses[i] == *PosePtr)
		{
			CurIdx = i;
			break;
		}
	}
	const int32 NextIdx = ((CurIdx + Delta) % Count + Count) % Count;
	*PosePtr = AllPoses[NextIdx];
	SyncDynamicWidgets();
	NotifyTrickOrProfileEdited();
}

void SCupSledLiveEditor::SyncDynamicWidgets()
{
	UCupSledSubsystem* Sub = OwnerSubsystem.Get();
	if (!IsValid(Sub))
	{
		return;
	}
	CupSled::Core::FSledFullProfile& Profile = Sub->GetMutableProfile();

	if (const auto* G = GetSelectedGrab())
	{
		if (GrabNameBox.IsValid())
		{
			GrabNameBox->SetText(FText::FromString(UTF8_TO_TCHAR(G->Name.c_str())));
		}
		if (GrabPoseCombo.IsValid())
		{
			GrabPoseCombo->SetSelectedItem(FindPoseOption(static_cast<uint8>(G->Visual.Pose)));
		}
	}

	if (const auto* G = GetSelectedGrind())
	{
		if (GrindNameBox.IsValid())
		{
			GrindNameBox->SetText(FText::FromString(UTF8_TO_TCHAR(G->Name.c_str())));
		}
		if (GrindPoseCombo.IsValid())
		{
			GrindPoseCombo->SetSelectedItem(FindPoseOption(static_cast<uint8>(G->Visual.Pose)));
		}
	}

	if (const auto* C = GetSelectedCartFlip())
	{
		if (CartFlipNameBox.IsValid())
		{
			CartFlipNameBox->SetText(FText::FromString(UTF8_TO_TCHAR(C->Name.c_str())));
		}
		if (CartFlipPoseCombo.IsValid())
		{
			CartFlipPoseCombo->SetSelectedItem(FindPoseOption(static_cast<uint8>(C->Pose)));
		}
	}

	for (int32 i = 0; i < 5; ++i)
	{
		if (SurfacePrefixBoxes[i].IsValid())
		{
			if (const auto* Mod = CupSled::Core::FindGrindSurfaceModifier(Profile.Tricks, kSurfaceOrder[i]))
			{
				SurfacePrefixBoxes[i]->SetText(FText::FromString(UTF8_TO_TCHAR(Mod->Prefix.c_str())));
			}
		}
	}

	for (int32 i = 0; i < 7; ++i)
	{
		if (FlipNameBoxes[i].IsValid())
		{
			if (const std::string* NamePtr = GetFlipNamePtr(Profile.Tricks.FlipConfig, i))
			{
				FlipNameBoxes[i]->SetText(FText::FromString(UTF8_TO_TCHAR(NamePtr->c_str())));
			}
		}
	}

	if (Sub->IsLivePreviewTrickEnabled())
	{
		if (ActiveTab == EEditorTab::AirGrabs)
		{
			Sub->SetLivePreviewTrick(true, SelectedGrabId, true, false);
		}
		else if (ActiveTab == EEditorTab::GrindsMods)
		{
			Sub->SetLivePreviewTrick(true, SelectedGrindId, false, false);
		}
		else if (ActiveTab == EEditorTab::CartFlips)
		{
			Sub->SetLivePreviewTrick(true, SelectedCartFlipId, false, true);
		}
	}

	RebuildLandmarksList();

	if (NotesTextBox.IsValid() && !NotesTextBox->HasKeyboardFocus() && !NotesTextBox->HasFocusedDescendants())
	{
		bSyncingNotesText = true;
		NotesTextBox->SetText(FText::FromString(Sub->GetPlaytestNotesText()));
		bSyncingNotesText = false;
	}
}

void SCupSledLiveEditor::RebuildLandmarksList()
{
	if (!LandmarksListBox.IsValid())
	{
		return;
	}
	LandmarksListBox->ClearChildren();

	UCupSledSubsystem* Sub = OwnerSubsystem.Get();
	if (!IsValid(Sub))
	{
		return;
	}

	const FSlateFontInfo RegularFont = FCoreStyle::GetDefaultFontStyle("Regular", 9);
	const FSlateFontInfo BtnFont = FCoreStyle::GetDefaultFontStyle("Bold", 9);

	TArray<ACupSledTricksitCamBuildable*> Cams;
	Sub->GetWorldTricksitCams(Cams);

	if (Cams.Num() == 0)
	{
		LandmarksListBox->AddSlot().AutoHeight().Padding(FMargin(2.0f, 3.0f))
		[
			SNew(STextBlock)
			.Font(RegularFont)
			.ColorAndOpacity(kTextMuted)
			.Text(INVTEXT("No Tricksit Cams placed in this world yet (Build Gun -> Organization -> Signs or click Spawn Here)."))
		];
	}

	for (ACupSledTricksitCamBuildable* Cam : Cams)
	{
		if (!IsValid(Cam))
		{
			continue;
		}
		TWeakObjectPtr<ACupSledTricksitCamBuildable> WeakCam(Cam);
		const FString HiddenPrefix = Cam->GetHiddenUntilDiscovered() ? TEXT("[HIDDEN] ") : TEXT("");
		const FString RowLabel = FString::Printf(
		    TEXT("%s%s (+%d) • %s • %.1fm (vis %.0fm)"), *HiddenPrefix, *Cam->GetLandmarkName(), Cam->GetBonusPoints(),
		    UTF8_TO_TCHAR(CupSled::Core::GetTricksitConditionLabel(Cam->GetConditionType())),
		    Cam->GetTriggerRadiusCm() / 100.0f, Cam->GetVisibleDistanceCm() / 100.0f);

		LandmarksListBox->AddSlot().AutoHeight().Padding(FMargin(0.0f, 2.0f))
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center).Padding(FMargin(2.0f, 0.0f, 4.0f, 0.0f))
			[
				SNew(STextBlock)
				.Font(RegularFont)
				.ColorAndOpacity(kTextPrimary)
				.AutoWrapText(true)
				.Text(FText::FromString(RowLabel))
			]
			+ SHorizontalBox::Slot().AutoWidth().Padding(FMargin(0.0f, 0.0f, 4.0f, 0.0f))
			[
				SNew(SButton)
				.IsFocusable(false)
				.ButtonColorAndOpacity(kBtnActive)
				.ContentPadding(FMargin(6.0f, 3.0f))
				.OnClicked_Lambda([this, WeakCam]()
				{
					if (UCupSledSubsystem* S = OwnerSubsystem.Get(); IsValid(S) && WeakCam.IsValid())
					{
						S->OpenTricksitEditor(WeakCam.Get());
					}
					return FReply::Handled();
				})
				[
					SNew(STextBlock).Font(BtnFont).ColorAndOpacity(FLinearColor::White).Text(INVTEXT("Edit"))
				]
			]
			+ SHorizontalBox::Slot().AutoWidth()
			[
				SNew(SButton)
				.IsFocusable(false)
				.ButtonColorAndOpacity(kBtnRed)
				.ContentPadding(FMargin(6.0f, 3.0f))
				.OnClicked_Lambda([this, WeakCam]()
				{
					if (UCupSledSubsystem* S = OwnerSubsystem.Get(); IsValid(S) && WeakCam.IsValid())
					{
						S->DismantleTricksitCam(WeakCam.Get());
						RebuildLandmarksList();
						SetStatusMessage(TEXT("Dismantled Tricksit Cam landmark."));
					}
					return FReply::Handled();
				})
				[
					SNew(STextBlock).Font(BtnFont).ColorAndOpacity(FLinearColor::White).Text(INVTEXT("Del"))
				]
			]
		];
	}

	TArray<ACupSledRespawnPointBuildable*> Respawns;
	Sub->GetWorldRespawnPoints(Respawns);
	for (ACupSledRespawnPointBuildable* Pt : Respawns)
	{
		if (!IsValid(Pt))
		{
			continue;
		}
		TWeakObjectPtr<ACupSledRespawnPointBuildable> WeakPt(Pt);
		const FString RpLabel =
		    FString::Printf(TEXT("%s #%d %s (vis %.0fm)"), Pt->GetIsSummitStart() ? TEXT("[SUMMIT]") : TEXT("[CP]"),
		                    Pt->GetOrderIndex(), *Pt->GetPointName(), Pt->GetVisibleDistanceCm() / 100.0f);

		LandmarksListBox->AddSlot().AutoHeight().Padding(FMargin(0.0f, 2.0f))
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center).Padding(FMargin(2.0f, 0.0f, 4.0f, 0.0f))
			[
				SNew(STextBlock)
				.Font(RegularFont)
				.ColorAndOpacity(kTextPrimary)
				.AutoWrapText(true)
				.Text(FText::FromString(RpLabel))
			]
			+ SHorizontalBox::Slot().AutoWidth().Padding(FMargin(0.0f, 0.0f, 4.0f, 0.0f))
			[
				SNew(SButton)
				.IsFocusable(false)
				.ButtonColorAndOpacity(kBtnActive)
				.ContentPadding(FMargin(6.0f, 3.0f))
				.OnClicked_Lambda([this, WeakPt]()
				{
					if (UCupSledSubsystem* S = OwnerSubsystem.Get(); IsValid(S) && WeakPt.IsValid())
					{
						S->OpenRespawnEditor(WeakPt.Get());
					}
					return FReply::Handled();
				})
				[
					SNew(STextBlock).Font(BtnFont).ColorAndOpacity(FLinearColor::White).Text(INVTEXT("Edit"))
				]
			]
			+ SHorizontalBox::Slot().AutoWidth()
			[
				SNew(SButton)
				.IsFocusable(false)
				.ButtonColorAndOpacity(kBtnRed)
				.ContentPadding(FMargin(6.0f, 3.0f))
				.OnClicked_Lambda([this, WeakPt]()
				{
					if (UCupSledSubsystem* S = OwnerSubsystem.Get(); IsValid(S) && WeakPt.IsValid())
					{
						S->DismantleRespawnPoint(WeakPt.Get());
						RebuildLandmarksList();
						SetStatusMessage(TEXT("Dismantled Respawn Point."));
					}
					return FReply::Handled();
				})
				[
					SNew(STextBlock).Font(BtnFont).ColorAndOpacity(FLinearColor::White).Text(INVTEXT("Del"))
				]
			]
		];
	}
}

void SCupSledLiveEditor::CommitBindingKey(const FKey& Key)
{
	if (CapturingKeybindIdx == 0 || CapturingKeybindIdx > 19 || !Key.IsValid())
	{
		CapturingKeybindIdx = 0;
		return;
	}

	if (Key == EKeys::Escape)
	{
		CapturingKeybindIdx = 0;
		SetStatusMessage(TEXT("Keybind capture cancelled."));
		return;
	}

	if (UCupSledSubsystem* Sub = OwnerSubsystem.Get(); IsValid(Sub))
	{
		if (std::string* TargetStr = GetKeybindStringPtr(Sub->GetMutableProfile().Keybinds, CapturingKeybindIdx))
		{
			const FString KeyFNameStr = Key.GetFName().ToString();
			const FTCHARToUTF8 Utf8(*KeyFNameStr);
			TargetStr->assign(Utf8.Get(), Utf8.Length());
			Sub->NotifyKeybindsModified();
			SetStatusMessage(FString::Printf(TEXT("Bound %s -> %s"), kKeybindSlots[CapturingKeybindIdx - 1].Label,
			                                 *Key.GetDisplayName().ToString()));
		}
	}

	CapturingKeybindIdx = 0;
	if (FSlateApplication::IsInitialized())
	{
		FSlateApplication::Get().SetAllUserFocusToGameViewport();
	}
}

FReply SCupSledLiveEditor::OnKeyDown(const FGeometry& /*MyGeometry*/, const FKeyEvent& InKeyEvent)
{
	if (CapturingKeybindIdx != 0)
	{
		CommitBindingKey(InKeyEvent.GetKey());
		return FReply::Handled();
	}
	if (InKeyEvent.GetKey() == EKeys::Escape)
	{
		if (bShowDevPasswordPrompt)
		{
			bShowDevPasswordPrompt = false;
			if (DevPasswordBox.IsValid())
			{
				DevPasswordBox->SetText(FText::GetEmpty());
			}
			if (FSlateApplication::IsInitialized())
			{
				FSlateApplication::Get().SetAllUserFocusToGameViewport();
			}
			return FReply::Handled();
		}
		if (UCupSledSubsystem* Sub = OwnerSubsystem.Get(); IsValid(Sub))
		{
			if (Sub->IsLiveEditorTakingKeyboardInput())
			{
				Sub->SavePlaytestNotesIfDirty();
				if (FSlateApplication::IsInitialized())
				{
					FSlateApplication::Get().SetAllUserFocusToGameViewport();
				}
				return FReply::Handled();
			}
		}
	}
	return FReply::Unhandled();
}

FReply SCupSledLiveEditor::OnPreviewMouseButtonDown(const FGeometry& /*MyGeometry*/, const FPointerEvent& MouseEvent)
{
	if (CapturingKeybindIdx != 0)
	{
		CommitBindingKey(MouseEvent.GetEffectingButton());
		return FReply::Handled();
	}
	return FReply::Unhandled();
}

TSharedRef<SWidget> SCupSledLiveEditor::MakeSectionTitle(const FString& Title) const
{
	const FSlateFontInfo SectionFont = FCoreStyle::GetDefaultFontStyle("Bold", 11);
	return SNew(SBorder)
		.BorderImage(FCoreStyle::Get().GetBrush("GenericWhiteBox"))
		.BorderBackgroundColor(kBgSection)
		.Padding(FMargin(6.0f, 3.0f))
		[
			SNew(STextBlock)
			.Font(SectionFont)
			.ColorAndOpacity(kAccentAmber)
			.ShadowOffset(FVector2D(1.0f, 1.0f))
			.ShadowColorAndOpacity(FLinearColor::Black)
			.Text(FText::FromString(Title))
		];
}

TSharedRef<SWidget> SCupSledLiveEditor::MakeDoubleParamRow(const FString& Label, const FString& Tooltip,
                                                           TFunction<double()> Getter, TFunction<void(double)> Setter,
                                                           double MinVal, double MaxVal, double Step,
                                                           int32 MaxFracDigits)
{
	const FSlateFontInfo LabelFont = FCoreStyle::GetDefaultFontStyle("Regular", 10);
	const FSlateFontInfo NumFont = FCoreStyle::GetDefaultFontStyle("Regular", 10);

	return SNew(SHorizontalBox)
		.ToolTipText(FText::FromString(Tooltip))
		+ SHorizontalBox::Slot()
		.FillWidth(1.0f)
		.VAlign(VAlign_Center)
		.Padding(FMargin(2.0f, 1.0f, 8.0f, 1.0f))
		[
			SNew(STextBlock)
			.Font(LabelFont)
			.ColorAndOpacity(kTextPrimary)
			.ShadowOffset(FVector2D(1.0f, 1.0f))
			.ShadowColorAndOpacity(FLinearColor::Black)
			.ToolTipText(FText::FromString(Tooltip))
			.Text(FText::FromString(Label))
		]
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		[
			SNew(SBox)
			.WidthOverride(165.0f)
			[
				SNew(SSpinBox<double>)
				.Font(NumFont)
				.MinValue(MinVal)
				.MaxValue(MaxVal)
				.MinSliderValue(MinVal)
				.MaxSliderValue(MaxVal)
				.Delta(Step)
				.MinFractionalDigits(0)
				.MaxFractionalDigits(MaxFracDigits)
				.ClearKeyboardFocusOnCommit(true)
				.RevertTextOnEscape(true)
				.ToolTipText(FText::FromString(Tooltip))
				.Value_Lambda([Getter]() { return Getter(); })
				.OnValueChanged_Lambda([Setter](double NewVal) { Setter(NewVal); })
				.OnValueCommitted_Lambda([Setter](double NewVal, ETextCommit::Type /*CommitType*/)
				{
					Setter(NewVal);
					if (FSlateApplication::IsInitialized())
					{
						FSlateApplication::Get().SetAllUserFocusToGameViewport();
					}
				})
			]
		];
}

TSharedRef<SWidget> SCupSledLiveEditor::MakeBoolParamRow(const FString& Label, const FString& Tooltip,
                                                         TFunction<bool()> Getter, TFunction<void(bool)> Setter)
{
	const FSlateFontInfo LabelFont = FCoreStyle::GetDefaultFontStyle("Regular", 10);
	return SNew(SHorizontalBox)
		.ToolTipText(FText::FromString(Tooltip))
		+ SHorizontalBox::Slot()
		.FillWidth(1.0f)
		.VAlign(VAlign_Center)
		.Padding(FMargin(2.0f, 2.0f, 8.0f, 2.0f))
		[
			SNew(STextBlock)
			.Font(LabelFont)
			.ColorAndOpacity(kTextPrimary)
			.ShadowOffset(FVector2D(1.0f, 1.0f))
			.ShadowColorAndOpacity(FLinearColor::Black)
			.ToolTipText(FText::FromString(Tooltip))
			.Text(FText::FromString(Label))
		]
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		[
			SNew(SCheckBox)
			.IsFocusable(false)
			.ToolTipText(FText::FromString(Tooltip))
			.IsChecked_Lambda([Getter]() { return Getter() ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
			.OnCheckStateChanged_Lambda([Setter](ECheckBoxState NewState) { Setter(NewState == ECheckBoxState::Checked); })
		];
}

TSharedRef<SWidget> SCupSledLiveEditor::BuildHeaderWidget()
{
	const FSlateFontInfo TitleFont = FCoreStyle::GetDefaultFontStyle("Bold", 14);
	const FSlateFontInfo BtnFont = FCoreStyle::GetDefaultFontStyle("Bold", 11);
	const FSlateFontInfo SmallBtnFont = FCoreStyle::GetDefaultFontStyle("Bold", 9);
	const FSlateFontInfo TeleFont = FCoreStyle::GetDefaultFontStyle("Regular", 10);

	return SNew(SVerticalBox)
		+ SVerticalBox::Slot()
		.AutoHeight()
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.FillWidth(1.0f)
			.VAlign(VAlign_Center)
			[
				SNew(SButton)
				.IsFocusable(false)
				.ButtonStyle(&FCoreStyle::Get().GetWidgetStyle<FButtonStyle>("NoBorder"))
				.ContentPadding(FMargin(0.0f))
				.OnClicked_Lambda([this]()
				{
					HandleTitleClick();
					return FReply::Handled();
				})
				[
					SNew(STextBlock)
					.Font(TitleFont)
					.ColorAndOpacity(kAccentAmber)
					.ShadowOffset(FVector2D(1.0f, 1.0f))
					.ShadowColorAndOpacity(FLinearColor::Black)
					.Text_Lambda([this]()
					{
						return FText::FromString(FString::Printf(
							TEXT("%s (%s)"),
							IsDevUnlocked() ? TEXT("FACTORY CART SLEDDING DEV EDITOR") : TEXT("FACTORY CART SLEDDING SETTINGS"),
							CUPSLED_MOD_VERSION_STR));
					})
				]
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			[
				SNew(SButton)
				.IsFocusable(false)
				.ButtonColorAndOpacity(kBtnRed)
				.ContentPadding(FMargin(10.0f, 3.0f))
				.OnClicked_Lambda([this]()
				{
					if (UCupSledSubsystem* Sub = OwnerSubsystem.Get(); IsValid(Sub))
					{
						Sub->CloseLiveEditor();
					}
					return FReply::Handled();
				})
				[
					SNew(STextBlock)
					.Font(BtnFont)
					.ColorAndOpacity(FLinearColor::White)
					.Text(INVTEXT("X Close"))
				]
			]
		]
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(FMargin(0.0f, 4.0f, 0.0f, 0.0f))
		[
			SNew(SBorder)
			.Visibility_Lambda([this]() { return (bShowDevPasswordPrompt && !IsDevUnlocked()) ? EVisibility::Visible : EVisibility::Collapsed; })
			.BorderImage(FCoreStyle::Get().GetBrush("GenericWhiteBox"))
			.BorderBackgroundColor(kBgCard)
			.Padding(FMargin(6.0f, 4.0f))
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center).Padding(FMargin(0.0f, 0.0f, 4.0f, 0.0f))
				[
					SAssignNew(DevPasswordBox, SEditableTextBox)
					.Font(TeleFont)
					.IsPassword(true)
					.RevertTextOnEscape(true)
					.ClearKeyboardFocusOnCommit(true)
					.HintText(INVTEXT("Passcode..."))
					.OnTextCommitted_Lambda([this](const FText& NewText, ETextCommit::Type CommitType)
					{
						if (CommitType == ETextCommit::OnEnter)
						{
							SubmitDevPasscode(NewText.ToString());
						}
					})
					.OnKeyDownHandler_Lambda([this](const FGeometry& /*MyGeometry*/, const FKeyEvent& InKeyEvent)
					{
						if (InKeyEvent.GetKey() == EKeys::Escape)
						{
							bShowDevPasswordPrompt = false;
							if (DevPasswordBox.IsValid())
							{
								DevPasswordBox->SetText(FText::GetEmpty());
							}
							if (FSlateApplication::IsInitialized())
							{
								FSlateApplication::Get().SetAllUserFocusToGameViewport();
							}
							return FReply::Handled();
						}
						return FReply::Unhandled();
					})
				]
				+ SHorizontalBox::Slot().AutoWidth().Padding(FMargin(0.0f, 0.0f, 4.0f, 0.0f))
				[
					SNew(SButton)
					.IsFocusable(false)
					.ButtonColorAndOpacity(kBtnGreen)
					.ContentPadding(FMargin(8.0f, 3.0f))
					.OnClicked_Lambda([this]()
					{
						const FString Candidate = DevPasswordBox.IsValid() ? DevPasswordBox->GetText().ToString() : FString();
						SubmitDevPasscode(Candidate);
						return FReply::Handled();
					})
					[
						SNew(STextBlock).Font(SmallBtnFont).ColorAndOpacity(FLinearColor::White).Text(INVTEXT("Unlock"))
					]
				]
				+ SHorizontalBox::Slot().AutoWidth()
				[
					SNew(SButton)
					.IsFocusable(false)
					.ButtonColorAndOpacity(kBtnInactive)
					.ContentPadding(FMargin(8.0f, 3.0f))
					.OnClicked_Lambda([this]()
					{
						bShowDevPasswordPrompt = false;
						if (DevPasswordBox.IsValid())
						{
							DevPasswordBox->SetText(FText::GetEmpty());
						}
						if (FSlateApplication::IsInitialized())
						{
							FSlateApplication::Get().SetAllUserFocusToGameViewport();
						}
						return FReply::Handled();
					})
					[
						SNew(STextBlock).Font(SmallBtnFont).ColorAndOpacity(FLinearColor::White).Text(INVTEXT("Cancel"))
					]
				]
			]
		]
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(FMargin(0.0f, 4.0f, 0.0f, 0.0f))
		[
			SNew(SBorder)
			.BorderImage(FCoreStyle::Get().GetBrush("GenericWhiteBox"))
			.BorderBackgroundColor(kBgCard)
			.Padding(FMargin(6.0f, 4.0f))
			[
				SNew(STextBlock)
				.Font(TeleFont)
				.ColorAndOpacity(kTextMuted)
				.AutoWrapText(true)
				.Text_Lambda([this]()
				{
					const UCupSledSubsystem* Sub = OwnerSubsystem.Get();
					if (!IsValid(Sub))
					{
						return INVTEXT("Telemetry unavailable");
					}
					const FCupSledLiveTelemetry T = Sub->GetLiveTelemetry();
					if (!T.bHasLocalDriver)
					{
						return INVTEXT("Controls: LMB+Mouse = Cart Flip | RMB+Mouse = Grab | Shift = Lean/Stomp | Ctrl+Mouse = Grind | Space = Jump | F6 = Hints | F7 = Menu");
					}
					const TCHAR* StateTag = T.bWipedOut ? TEXT("WIPEOUT") : (T.bGrinding ? TEXT("GRIND") : (T.bAirborne ? TEXT("AIR") : (T.bBladeActive ? TEXT("BLADE") : TEXT("CARVE"))));
					return FText::FromString(FString::Printf(
						TEXT("%.0f km/h | Bank %.1f\u00B0 | %s | Trick: %s | Score: %d"),
						T.SpeedKmh,
						T.BankDeg,
						StateTag,
						T.ActiveTrickLabel.IsEmpty() ? TEXT("-") : *T.ActiveTrickLabel,
						T.SessionScore));
				})
			]
		];
}

TSharedRef<SWidget> SCupSledLiveEditor::BuildTabBarWidget()
{
	const FSlateFontInfo TabFont = FCoreStyle::GetDefaultFontStyle("Bold", 9);

	auto MakeTabRow = [this, TabFont](const FTabDef* Tabs, int32 Count) -> TSharedRef<SHorizontalBox>
	{
		TSharedRef<SHorizontalBox> RowBox = SNew(SHorizontalBox);
		for (int32 Col = 0; Col < Count; ++Col)
		{
			const uint8 IdxU8 = Tabs[Col].Index;
			const TCHAR* Label = Tabs[Col].Label;
			RowBox->AddSlot()
			.FillWidth(1.0f)
			.Padding(FMargin(Col == 0 ? 0.0f : 3.0f, 0.0f, 0.0f, 0.0f))
			[
				SNew(SButton)
				.IsFocusable(false)
				.HAlign(HAlign_Center)
				.ContentPadding(FMargin(4.0f, 5.0f))
				.ButtonColorAndOpacity_Lambda([this, IdxU8]()
				{
					return static_cast<uint8>(ActiveTab) == IdxU8 ? FSlateColor(kBtnActive) : FSlateColor(kBtnInactive);
				})
				.OnClicked_Lambda([this, IdxU8]()
				{
					ActiveTab = static_cast<EEditorTab>(IdxU8);
					SyncDynamicWidgets();
					return FReply::Handled();
				})
				[
					SNew(STextBlock)
					.Font(TabFont)
					.ColorAndOpacity(FLinearColor::White)
					.ShadowOffset(FVector2D(1.0f, 1.0f))
					.ShadowColorAndOpacity(FLinearColor::Black)
					.Text(FText::FromString(Label))
				]
			];
		}
		return RowBox;
	};

	return SNew(SVerticalBox)
		+ SVerticalBox::Slot()
		.AutoHeight()
		[
			MakeTabRow(kPlayerTabs, 3)
		]
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(FMargin(0.0f, 3.0f, 0.0f, 0.0f))
		[
			SNew(SBox)
			.Visibility_Lambda([this]() { return IsDevUnlocked() ? EVisibility::Visible : EVisibility::Collapsed; })
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()
				[
					MakeTabRow(kDevTabsRow1, 4)
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.0f, 3.0f, 0.0f, 0.0f))
				[
					MakeTabRow(kDevTabsRow2, 3)
				]
			]
		];
}

TSharedRef<SWidget> SCupSledLiveEditor::BuildFooterWidget()
{
	const FSlateFontInfo StatusFont = FCoreStyle::GetDefaultFontStyle("Regular", 9);
	const FSlateFontInfo BtnFont = FCoreStyle::GetDefaultFontStyle("Bold", 10);

	return SNew(SVerticalBox)
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(FMargin(0.0f, 0.0f, 0.0f, 4.0f))
		[
			SNew(STextBlock)
			.Font(StatusFont)
			.AutoWrapText(true)
			.ColorAndOpacity_Lambda([this]()
			{
				return bStatusIsError ? FSlateColor(CupSled::UI::Srgb01ToLinear(1.0, 0.35, 0.35, 1.0f)) : FSlateColor(kTextMuted);
			})
			.Text_Lambda([this]() { return FText::FromString(StatusMessage); })
		]
		+ SVerticalBox::Slot()
		.AutoHeight()
		[
			SNew(SHorizontalBox)
			.Visibility_Lambda([this]() { return IsDevUnlocked() ? EVisibility::Collapsed : EVisibility::Visible; })
			+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(FMargin(0.0f, 0.0f, 4.0f, 0.0f))
			[
				SNew(SButton)
				.IsFocusable(false)
				.HAlign(HAlign_Center)
				.ButtonColorAndOpacity(kBtnGreen)
				.ContentPadding(FMargin(6.0f, 5.0f))
				.OnClicked_Lambda([this]()
				{
					if (UCupSledSubsystem* Sub = OwnerSubsystem.Get(); IsValid(Sub))
					{
						FString Msg;
						const bool bOk = Sub->SaveUserSettingsToDisk(Msg);
						SetStatusMessage(bOk ? TEXT("Saved UI, audio & keybind settings.") : Msg, !bOk);
					}
					return FReply::Handled();
				})
				[
					SNew(STextBlock).Font(BtnFont).ColorAndOpacity(FLinearColor::White).Text(INVTEXT("Save Settings"))
				]
			]
			+ SHorizontalBox::Slot().FillWidth(1.0f)
			[
				SNew(SButton)
				.IsFocusable(false)
				.HAlign(HAlign_Center)
				.ButtonColorAndOpacity(kBtnRed)
				.ContentPadding(FMargin(6.0f, 5.0f))
				.OnClicked_Lambda([this]()
				{
					if (UCupSledSubsystem* Sub = OwnerSubsystem.Get(); IsValid(Sub))
					{
						CapturingKeybindIdx = 0;
						Sub->ResetUserSettingsToDefaults();
						SyncDynamicWidgets();
						SetStatusMessage(TEXT("Reset UI, audio & keybind settings to defaults."));
					}
					return FReply::Handled();
				})
				[
					SNew(STextBlock).Font(BtnFont).ColorAndOpacity(FLinearColor::White).Text(INVTEXT("Reset UI & Keys"))
				]
			]
		]
		+ SVerticalBox::Slot()
		.AutoHeight()
		[
			SNew(SVerticalBox)
			.Visibility_Lambda([this]() { return IsDevUnlocked() ? EVisibility::Visible : EVisibility::Collapsed; })
			+ SVerticalBox::Slot().AutoHeight()
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(FMargin(0.0f, 0.0f, 4.0f, 0.0f))
				[
					SNew(SButton)
					.IsFocusable(false)
					.HAlign(HAlign_Center)
					.ButtonColorAndOpacity(kBtnInactive)
					.ContentPadding(FMargin(6.0f, 5.0f))
					.OnClicked_Lambda([this]()
					{
						if (UCupSledSubsystem* Sub = OwnerSubsystem.Get(); IsValid(Sub))
						{
							FString Msg;
							const bool bOk = Sub->SaveEditorProfileToDisk(Msg);
							SetStatusMessage(bOk ? (TEXT("Saved profile: ") + Msg) : Msg, !bOk);
						}
						return FReply::Handled();
					})
					[
						SNew(STextBlock).Font(BtnFont).ColorAndOpacity(FLinearColor::White).Text(INVTEXT("Save Profile"))
					]
				]
				+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(FMargin(0.0f, 0.0f, 4.0f, 0.0f))
				[
					SNew(SButton)
					.IsFocusable(false)
					.HAlign(HAlign_Center)
					.ButtonColorAndOpacity(kBtnGreen)
					.ContentPadding(FMargin(6.0f, 5.0f))
					.OnClicked_Lambda([this]()
					{
						if (UCupSledSubsystem* Sub = OwnerSubsystem.Get(); IsValid(Sub))
						{
							FString Msg;
							const bool bOk = Sub->ExportFinalProfileToDisk(Msg);
							SetStatusMessage(bOk ? (TEXT("Exported: ") + Msg) : Msg, !bOk);
						}
						return FReply::Handled();
					})
					[
						SNew(STextBlock).Font(BtnFont).ColorAndOpacity(FLinearColor::White).Text(INVTEXT("Export File"))
					]
				]
				+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(FMargin(0.0f, 0.0f, 4.0f, 0.0f))
				[
					SNew(SButton)
					.IsFocusable(false)
					.HAlign(HAlign_Center)
					.ButtonColorAndOpacity(kBtnActive)
					.ContentPadding(FMargin(6.0f, 5.0f))
					.OnClicked_Lambda([this]()
					{
						if (UCupSledSubsystem* Sub = OwnerSubsystem.Get(); IsValid(Sub))
						{
							FString Msg;
							const bool bOk = Sub->ExportFinalProfileToClipboard(Msg);
							SetStatusMessage(Msg, !bOk);
						}
						return FReply::Handled();
					})
					[
						SNew(STextBlock).Font(BtnFont).ColorAndOpacity(FLinearColor::White).Text(INVTEXT("Copy JSON"))
					]
				]
				+ SHorizontalBox::Slot().FillWidth(1.0f)
				[
					SNew(SButton)
					.IsFocusable(false)
					.HAlign(HAlign_Center)
					.ButtonColorAndOpacity(kBtnInactive)
					.ContentPadding(FMargin(6.0f, 5.0f))
					.OnClicked_Lambda([this]()
					{
						if (UCupSledSubsystem* Sub = OwnerSubsystem.Get(); IsValid(Sub))
						{
							FString Msg;
							const bool bOk = Sub->ImportProfileFromClipboard(Msg);
							SyncDynamicWidgets();
							SetStatusMessage(Msg, !bOk);
						}
						return FReply::Handled();
					})
					[
						SNew(STextBlock).Font(BtnFont).ColorAndOpacity(FLinearColor::White).Text(INVTEXT("Import Clip"))
					]
				]
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.0f, 4.0f, 0.0f, 0.0f))
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(FMargin(0.0f, 0.0f, 4.0f, 0.0f))
				[
					SNew(SButton)
					.IsFocusable(false)
					.HAlign(HAlign_Center)
					.ButtonColorAndOpacity(kBtnInactive)
					.ContentPadding(FMargin(6.0f, 4.0f))
					.OnClicked_Lambda([this]()
					{
						if (UCupSledSubsystem* Sub = OwnerSubsystem.Get(); IsValid(Sub))
						{
							const UWorld* World = Sub->GetWorld();
							if (!IsValid(World) || World->GetNetMode() == NM_Client)
							{
								SetStatusMessage(TEXT("Offline cleanup runs on host/server authority."), true);
								return FReply::Handled();
							}
							int32 CleanedPlayers = 0;
							int32 CleanedCarts = 0;
							Sub->RunOfflineAndAbandonedCleanupOnAuthority(true, 0.0, &CleanedPlayers, &CleanedCarts);
							SetStatusMessage(FString::Printf(
								TEXT("Cleaned %d offline body/bodies and %d abandoned cart(s)."),
								CleanedPlayers,
								CleanedCarts));
						}
						return FReply::Handled();
					})
					[
						SNew(STextBlock).Font(BtnFont).ColorAndOpacity(FLinearColor::White).Text(INVTEXT("Cleanup Offline"))
					]
				]
				+ SHorizontalBox::Slot().FillWidth(1.0f)
				[
					SNew(SButton)
					.IsFocusable(false)
					.HAlign(HAlign_Center)
					.ButtonColorAndOpacity(kBtnRed)
					.ContentPadding(FMargin(6.0f, 4.0f))
					.OnClicked_Lambda([this]()
					{
						if (UCupSledSubsystem* Sub = OwnerSubsystem.Get(); IsValid(Sub))
						{
							Sub->LockDevMenu();
						}
						CapturingKeybindIdx = 0;
						bShowDevPasswordPrompt = false;
						ActiveTab = EEditorTab::Help;
						SyncDynamicWidgets();
						SetStatusMessage(TEXT("Developer menu locked."));
						return FReply::Handled();
					})
					[
						SNew(STextBlock).Font(BtnFont).ColorAndOpacity(FLinearColor::White).Text(INVTEXT("Lock Dev"))
					]
				]
			]
		];
}

TSharedRef<SWidget> SCupSledLiveEditor::MakeLivePreviewBar(uint8 PreviewKind)
{
	const FSlateFontInfo BtnFont = FCoreStyle::GetDefaultFontStyle("Bold", 9);

	return SNew(SBorder)
		.BorderImage(FCoreStyle::Get().GetBrush("GenericWhiteBox"))
		.BorderBackgroundColor(CupSled::UI::Srgb01ToLinear(0.11, 0.13, 0.17, 0.96f))
		.Padding(FMargin(6.0f))
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot()
			.AutoHeight()
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(FMargin(0.0f, 0.0f, 4.0f, 0.0f))
				[
					SNew(SButton)
					.IsFocusable(false)
					.HAlign(HAlign_Center)
					.ContentPadding(FMargin(6.0f, 4.0f))
					.ButtonColorAndOpacity_Lambda([this]()
					{
						const UCupSledSubsystem* Sub = OwnerSubsystem.Get();
						return (IsValid(Sub) && Sub->IsLivePreviewTrickEnabled()) ? FSlateColor(kBtnGreen) : FSlateColor(kBtnInactive);
					})
					.OnClicked_Lambda([this, PreviewKind]()
					{
						if (UCupSledSubsystem* Sub = OwnerSubsystem.Get(); IsValid(Sub))
						{
							const bool bWantGrab = (PreviewKind == 0);
							const bool bWantFlip = (PreviewKind == 2);
							const uint8 TrickId = bWantFlip ? SelectedCartFlipId : (bWantGrab ? SelectedGrabId : SelectedGrindId);
							const bool bSameKind = Sub->IsLivePreviewTrickEnabled() &&
								(Sub->IsLivePreviewTrickGrab() == bWantGrab) &&
								(Sub->IsLivePreviewTrickCartFlip() == bWantFlip);
							const bool bNext = !bSameKind;
							Sub->SetLivePreviewTrick(bNext, TrickId, bWantGrab, bWantFlip);
							SetStatusMessage(bNext
								? TEXT("Live 3D preview ON (test poses/flips right on the parked cart).")
								: TEXT("Live 3D trick preview OFF."));
						}
						return FReply::Handled();
					})
					[
						SNew(STextBlock)
						.Font(BtnFont)
						.ColorAndOpacity(FLinearColor::White)
						.Text_Lambda([this, PreviewKind]()
						{
							const UCupSledSubsystem* Sub = OwnerSubsystem.Get();
							return (IsValid(Sub) && Sub->IsLivePreviewTrickEnabled())
								? INVTEXT("Previewing ON Sled (Click to Stop)")
								: (PreviewKind == 2 ? INVTEXT("Preview Spinning Cart Flip ON Sled") : INVTEXT("Preview Selected Pose ON Sled"));
						})
					]
				]
				+ SHorizontalBox::Slot().AutoWidth()
				[
					SNew(SButton)
					.IsFocusable(false)
					.ButtonColorAndOpacity(kBtnInactive)
					.ContentPadding(FMargin(8.0f, 4.0f))
					.OnClicked_Lambda([this]()
					{
						if (UCupSledSubsystem* Sub = OwnerSubsystem.Get(); IsValid(Sub))
						{
							Sub->SetLivePreviewTrick(false, 0, true, false);
							Sub->SetLivePreviewBank(false, 0.0f);
							Sub->SetLivePreviewCamYaw(0.0f);
							SetStatusMessage(TEXT("Reset live world preview."));
						}
						return FReply::Handled();
					})
					[
						SNew(STextBlock).Font(BtnFont).ColorAndOpacity(FLinearColor::White).Text(INVTEXT("Reset Preview"))
					]
				]
			]
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(FMargin(0.0f, 3.0f, 0.0f, 0.0f))
			[
				MakeDoubleParamRow(
					TEXT("Preview Cam Angle (deg)"),
					TEXT("ELI5: Spins the camera around your parked cart so you can inspect poses from any side."),
					[this]() { const auto* S = OwnerSubsystem.Get(); return IsValid(S) ? S->GetLivePreviewCamYaw() : 0.0; },
					[this](double V) { if (auto* S = OwnerSubsystem.Get(); IsValid(S)) S->SetLivePreviewCamYaw(static_cast<float>(V)); },
					-180.0, 180.0, 1.0, 1)
			]
		];
}

TSharedRef<SWidget> SCupSledLiveEditor::MakeTrickVisualRows(TFunction<CupSled::Core::FTrickVisualSpec*()> GetVisualFn)
{
	auto AxisRow = [this, GetVisualFn](const FString& Label, int32 FieldGroup, double Lo, double Hi,
	                                   double Step) -> TSharedRef<SWidget>
	{
		const FSlateFontInfo RowFont = FCoreStyle::GetDefaultFontStyle("Regular", 10);
		auto GetAxis = [GetVisualFn, FieldGroup](int32 AxisIdx) -> double
		{
			if (const auto* V = GetVisualFn())
			{
				const CupSled::Core::DVec3& Vec = (FieldGroup == 0)   ? V->PioneerOffsetCm
				                                  : (FieldGroup == 1) ? V->PioneerRotDeg
				                                  : (FieldGroup == 2) ? V->SledOffsetCm
				                                                      : V->SledRotDeg;
				return AxisIdx == 0 ? Vec.X : (AxisIdx == 1 ? Vec.Y : Vec.Z);
			}
			return 0.0;
		};
		auto SetAxis = [this, GetVisualFn, FieldGroup](int32 AxisIdx, double Val)
		{
			if (auto* V = GetVisualFn())
			{
				CupSled::Core::DVec3& Vec = (FieldGroup == 0)   ? V->PioneerOffsetCm
				                            : (FieldGroup == 1) ? V->PioneerRotDeg
				                            : (FieldGroup == 2) ? V->SledOffsetCm
				                                                : V->SledRotDeg;
				if (AxisIdx == 0)
					Vec.X = Val;
				else if (AxisIdx == 1)
					Vec.Y = Val;
				else
					Vec.Z = Val;
				NotifyTrickOrProfileEdited();
			}
		};

		TSharedRef<SHorizontalBox> Row = SNew(SHorizontalBox);
		Row->AddSlot().FillWidth(1.0f).VAlign(
		    VAlign_Center)[SNew(STextBlock).Font(RowFont).ColorAndOpacity(kTextPrimary).Text(FText::FromString(Label))];
		for (int32 Axis = 0; Axis < 3; ++Axis)
		{
			Row->AddSlot().AutoWidth().Padding(FMargin(3.0f, 1.0f, 0.0f, 1.0f))
			[
				SNew(SBox).WidthOverride(88.0f)
				[
					SNew(SSpinBox<double>)
					.Font(RowFont)
					.MinValue(Lo).MaxValue(Hi)
					.MinSliderValue(Lo).MaxSliderValue(Hi)
					.Delta(Step)
					.MinFractionalDigits(0).MaxFractionalDigits(1)
					.ClearKeyboardFocusOnCommit(true)
					.RevertTextOnEscape(true)
					.Value_Lambda([GetAxis, Axis]() { return GetAxis(Axis); })
					.OnValueChanged_Lambda([SetAxis, Axis](double V) { SetAxis(Axis, V); })
					.OnValueCommitted_Lambda([SetAxis, Axis](double V, ETextCommit::Type /*Type*/)
					{
						SetAxis(Axis, V);
						if (FSlateApplication::IsInitialized())
						{
							FSlateApplication::Get().SetAllUserFocusToGameViewport();
						}
					})
				]
			];
		}
		return Row;
	};

	const FSlateFontInfo BtnFont = FCoreStyle::GetDefaultFontStyle("Bold", 9);

	return SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight() [ AxisRow(TEXT("Pioneer Pos X/Y/Z"), 0, -300.0, 300.0, 1.0) ]
		+ SVerticalBox::Slot().AutoHeight() [ AxisRow(TEXT("Pioneer Rot P/Y/R"), 1, -180.0, 180.0, 1.0) ]
		+ SVerticalBox::Slot().AutoHeight() [ AxisRow(TEXT("Sled Pos X/Y/Z"), 2, -300.0, 300.0, 1.0) ]
		+ SVerticalBox::Slot().AutoHeight() [ AxisRow(TEXT("Sled Rot P/Y/R"), 3, -180.0, 180.0, 1.0) ]
		+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.0f, 4.0f, 0.0f, 0.0f))
		[
			SNew(SButton)
			.IsFocusable(false)
			.HAlign(HAlign_Center)
			.ButtonColorAndOpacity(kBtnInactive)
			.ContentPadding(FMargin(6.0f, 3.0f))
			.OnClicked_Lambda([this, GetVisualFn]()
			{
				if (auto* V = GetVisualFn())
				{
					V->PioneerOffsetCm = {};
					V->PioneerRotDeg = {};
					V->SledOffsetCm = {};
					V->SledRotDeg = {};
					NotifyTrickOrProfileEdited();
					SetStatusMessage(TEXT("Zeroed visual offsets and rotations for selected trick."));
				}
				return FReply::Handled();
			})
			[
				SNew(STextBlock).Font(BtnFont).ColorAndOpacity(FLinearColor::White).Text(INVTEXT("Zero Selected Visual Offsets & Rotations"))
			]
		];
}

TSharedRef<SWidget> SCupSledLiveEditor::MakePosePickerRow(uint8 TabKind,
                                                          TSharedPtr<SComboBox<TSharedPtr<uint8>>>& OutCombo,
                                                          TFunction<void(CupSled::Core::EPioneerPoseId)> OnPosePicked)
{
	const FSlateFontInfo SmallBold = FCoreStyle::GetDefaultFontStyle("Bold", 9);
	const FSlateFontInfo RegularFont = FCoreStyle::GetDefaultFontStyle("Regular", 10);

	OutCombo = SNew(SComboBox<TSharedPtr<uint8>>)
		.IsFocusable(false)
		.OptionsSource(&PoseOptions)
		.InitiallySelectedItem(PoseOptions.Num() > 0 ? PoseOptions[0] : nullptr)
		.OnGenerateWidget_Lambda([RegularFont](TSharedPtr<uint8> Item)
		{
			const auto Pose = static_cast<CupSled::Core::EPioneerPoseId>(Item.IsValid() ? *Item : 0);
			return SNew(STextBlock)
				.Font(RegularFont)
				.ColorAndOpacity(kTextPrimary)
				.Text(FText::FromString(UTF8_TO_TCHAR(CupSled::Core::GetPoseDisplayLabel(Pose))));
		})
		.OnSelectionChanged_Lambda([OnPosePicked](TSharedPtr<uint8> Item, ESelectInfo::Type SelectInfo)
		{
			if (!Item.IsValid() || SelectInfo == ESelectInfo::Direct)
			{
				return;
			}
			OnPosePicked(static_cast<CupSled::Core::EPioneerPoseId>(*Item));
		})
		[
			SNew(STextBlock)
			.Font(RegularFont)
			.ColorAndOpacity(kTextPrimary)
			.Text_Lambda([this, TabKind]() { return FText::FromString(GetSelectedPoseLabel(TabKind)); })
		];

	return SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(FMargin(2.0f, 0.0f, 6.0f, 0.0f))
		[
			SNew(STextBlock).Font(RegularFont).ColorAndOpacity(kTextPrimary).Text(INVTEXT("Pioneer Pose"))
		]
		+ SHorizontalBox::Slot().AutoWidth().Padding(FMargin(0.0f, 0.0f, 3.0f, 0.0f))
		[
			SNew(SButton)
			.IsFocusable(false)
			.ButtonColorAndOpacity(kBtnInactive)
			.ContentPadding(FMargin(6.0f, 3.0f))
			.OnClicked_Lambda([this, TabKind]() { StepPoseSelection(TabKind, -1); return FReply::Handled(); })
			[
				SNew(STextBlock).Font(SmallBold).ColorAndOpacity(FLinearColor::White).Text(INVTEXT("<"))
			]
		]
		+ SHorizontalBox::Slot().FillWidth(1.0f)
		[
			OutCombo.ToSharedRef()
		]
		+ SHorizontalBox::Slot().AutoWidth().Padding(FMargin(3.0f, 0.0f, 0.0f, 0.0f))
		[
			SNew(SButton)
			.IsFocusable(false)
			.ButtonColorAndOpacity(kBtnInactive)
			.ContentPadding(FMargin(6.0f, 3.0f))
			.OnClicked_Lambda([this, TabKind]() { StepPoseSelection(TabKind, 1); return FReply::Handled(); })
			[
				SNew(STextBlock).Font(SmallBold).ColorAndOpacity(FLinearColor::White).Text(INVTEXT(">"))
			]
		];
}

TSharedRef<SWidget> SCupSledLiveEditor::BuildFeelTuningTab()
{
	const FSlateFontInfo BtnFont = FCoreStyle::GetDefaultFontStyle("Bold", 10);
	const FSlateFontInfo HintFont = FCoreStyle::GetDefaultFontStyle("Regular", 9);

	auto TGet = [this](auto MemPtr) -> double
	{
		const UCupSledSubsystem* Sub = OwnerSubsystem.Get();
		return IsValid(Sub) ? Sub->GetActiveConfig().*MemPtr : 0.0;
	};
	auto TSet = [this](auto MemPtr, double Val)
	{
		if (UCupSledSubsystem* Sub = OwnerSubsystem.Get(); IsValid(Sub))
		{
			Sub->GetMutableProfile().Tuning.*MemPtr = Val;
			Sub->NotifyTuningModified();
		}
	};

	auto PresetBtn = [this, BtnFont](const FString& Label, const FString& PresetKey,
	                                 const FString& Tooltip) -> TSharedRef<SWidget>
	{
		return SNew(SButton)
			.IsFocusable(false)
			.HAlign(HAlign_Center)
			.ToolTipText(FText::FromString(Tooltip))
			.ButtonColorAndOpacity(kBtnInactive)
			.ContentPadding(FMargin(6.0f, 4.0f))
			.OnClicked_Lambda([this, PresetKey]()
			{
				if (UCupSledSubsystem* Sub = OwnerSubsystem.Get(); IsValid(Sub))
				{
					FString Msg;
					const bool bOk = Sub->ApplyConfigPreset(PresetKey, Msg);
					SetStatusMessage(Msg, !bOk);
				}
				return FReply::Handled();
			})
			[
				SNew(STextBlock).Font(BtnFont).ColorAndOpacity(FLinearColor::White).Text(FText::FromString(Label))
			];
	};

	return SNew(SScrollBox)
		+ SScrollBox::Slot().Padding(FMargin(0.0f, 0.0f, 0.0f, 4.0f))
		[
			SNew(STextBlock)
			.Font(HintFont)
			.AutoWrapText(true)
			.ColorAndOpacity(kTextMuted)
			.Text(INVTEXT("Hover any slider or toggle for an ELI5 explanation of how it affects sled feel. Most sliders tune paired physics values together automatically."))
		]
		+ SScrollBox::Slot().Padding(FMargin(0.0f, 0.0f, 0.0f, 6.0f))
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(FMargin(0.0f, 0.0f, 4.0f, 0.0f)) [ PresetBtn(TEXT("Preset: Tony Hawk Default"), TEXT("default"), TEXT("Balanced Tony Hawk / SSX carving, sticky humps, and crisp tricks.")) ]
			+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(FMargin(0.0f, 0.0f, 4.0f, 0.0f)) [ PresetBtn(TEXT("Preset: Chill"), TEXT("chill"), TEXT("Slower, gentler speeds for tight factories and technical rail lines.")) ]
			+ SHorizontalBox::Slot().FillWidth(1.0f) [ PresetBtn(TEXT("Preset: Hyper"), TEXT("hyper"), TEXT("Extreme downhill speeds, giant ollies, and super-fast air spins.")) ]
		]
		+ SScrollBox::Slot().Padding(FMargin(0.0f, 2.0f)) [ MakeSectionTitle(TEXT("EVERYDAY FEEL SLIDERS (HOVER FOR ELI5 GUIDE)")) ]
		+ SScrollBox::Slot()
		[
			MakeDoubleParamRow(
				TEXT("Top Speed (km/h)"),
				TEXT("ELI5: The fastest the cart can go flat-out down a mountain (in km/h). Automatically scales speed-FOV zoom so fast runs still look thrilling."),
				[this]() { const auto* S = OwnerSubsystem.Get(); return IsValid(S) ? S->GetActiveConfig().MaxSpeedCmPerSec * 0.036 : 378.0; },
				[this](double V)
				{
					if (auto* S = OwnerSubsystem.Get(); IsValid(S))
					{
						const double CmPerSec = V / 0.036;
						S->GetMutableProfile().Tuning.MaxSpeedCmPerSec = CmPerSec;
						S->GetMutableProfile().Tuning.CameraFovMaxSpeedCmPerSec = FMath::Clamp(CmPerSec * 0.42, 1200.0, 9000.0);
						S->NotifyTuningModified();
					}
				},
				36.0, 540.0, 5.0, 0)
		]
		+ SScrollBox::Slot()
		[
			MakeDoubleParamRow(
				TEXT("Flat Push Speed (km/h)"),
				TEXT("ELI5: How fast holding W pushes you on flat foundations. Automatically adjusts push acceleration so starting from a standstill feels snappy too."),
				[this]() { const auto* S = OwnerSubsystem.Get(); return IsValid(S) ? S->GetActiveConfig().FlatPushMaxSpeedCmPerSec * 0.036 : 108.0; },
				[this](double V)
				{
					if (auto* S = OwnerSubsystem.Get(); IsValid(S))
					{
						const double CmPerSec = V / 0.036;
						S->GetMutableProfile().Tuning.FlatPushMaxSpeedCmPerSec = CmPerSec;
						S->GetMutableProfile().Tuning.FlatPushAccelCmPerSec2 = FMath::Clamp(CmPerSec * 0.45, 300.0, 4500.0);
						S->NotifyTuningModified();
					}
				},
				15.0, 180.0, 2.0, 0)
		]
		+ SScrollBox::Slot()
		[
			MakeDoubleParamRow(
				TEXT("Downhill Gravity Boost"),
				TEXT("ELI5: How fast hills and ramps speed you up. Higher = small hills launch you faster; lower = realistic gentle cruising."),
				[TGet]() { return TGet(&CupSled::Core::FSledTuningConfig::DownhillSlopeBoost); },
				[TSet](double V) { TSet(&CupSled::Core::FSledTuningConfig::DownhillSlopeBoost, V); },
				0.8, 3.5, 0.05, 2)
		]
		+ SScrollBox::Slot()
		[
			MakeDoubleParamRow(
				TEXT("Braking Power"),
				TEXT("ELI5: How hard holding S digs your snow edge in to stop before a cliff or line up a rail grind."),
				[TGet]() { return TGet(&CupSled::Core::FSledTuningConfig::EdgeBrakeDecelCmPerSec2); },
				[TSet](double V) { TSet(&CupSled::Core::FSledTuningConfig::EdgeBrakeDecelCmPerSec2, V); },
				500.0, 8000.0, 100.0, 0)
		]
		+ SScrollBox::Slot()
		[
			MakeDoubleParamRow(
				TEXT("Carve Sharpness"),
				TEXT("ELI5: How tightly A and D turn you. Automatically dials sideways snow grip up/down with it so tight carves bite cleanly without spinning out."),
				[TGet]() { return TGet(&CupSled::Core::FSledTuningConfig::CarveYawRateRadPerSec); },
				[this](double V)
				{
					if (auto* S = OwnerSubsystem.Get(); IsValid(S))
					{
						S->GetMutableProfile().Tuning.CarveYawRateRadPerSec = V;
						S->GetMutableProfile().Tuning.CarveLateralGripPeakCmPerSec2 = FMath::Clamp(V * 1620.0, 800.0, 14000.0);
						S->NotifyTuningModified();
					}
				},
				0.5, 6.0, 0.1, 2)
		]
		+ SScrollBox::Slot()
		[
			MakeDoubleParamRow(
				TEXT("Ground Stickiness (Anti-Bounce)"),
				TEXT("ELI5: Keeps your board hugged to gentle bumps, seams, and rolling hills instead of popping into accidental air. Still lets you fly off real ramps or Space jumps!"),
				[TGet]() { return TGet(&CupSled::Core::FSledTuningConfig::GroundStickiness); },
				[this](double V)
				{
					if (auto* S = OwnerSubsystem.Get(); IsValid(S))
					{
						S->GetMutableProfile().Tuning.GroundStickiness = V;
						S->GetMutableProfile().Tuning.BumpStopMultiplier = FMath::Clamp(3.4 - 0.8 * V, 1.4, 4.0);
						S->GetMutableProfile().Tuning.NoseRockerBoost = FMath::Clamp(1.6 - 0.35 * V, 1.0, 2.5);
						S->NotifyTuningModified();
					}
				},
				0.0, 1.5, 0.05, 2)
		]
		+ SScrollBox::Slot()
		[
			MakeDoubleParamRow(
				TEXT("Lean Forward Pump & Stomp (Shift)"),
				TEXT("ELI5: Holding Shift leans forward for extra speed AND pushes down to stomp small humps flat instead of catching unwanted air. Tapping Space to ollie temporarily cancels the downforce until you land cleanly!"),
				[TGet]() { return TGet(&CupSled::Core::FSledTuningConfig::LeanPumpStrength); },
				[this](double V)
				{
					if (auto* S = OwnerSubsystem.Get(); IsValid(S))
					{
						auto& T = S->GetMutableProfile().Tuning;
						T.LeanPumpStrength = V;
						T.LeanAirStompAccelCmPerSec2 = FMath::Clamp(1350.0 * V, 0.0, 3500.0);
						T.LeanSlopeBoostBonus = FMath::Clamp(0.28 * V, 0.0, 1.2);
						S->NotifyTuningModified();
					}
				},
				0.0, 2.5, 0.05, 2)
		]
		+ SScrollBox::Slot()
		[
			MakeDoubleParamRow(
				TEXT("Quarter-Pipe Snap"),
				TEXT("ELI5: How strongly the cart hugs up curved quarter-pipe ramps so you shoot straight up for vert air instead of slamming into the curve. Hold Shift (Lean Forward) at the lip to step cleanly onto the upper deck."),
				[TGet]() { return TGet(&CupSled::Core::FSledTuningConfig::VertRampSnapStrength); },
				[TSet](double V) { TSet(&CupSled::Core::FSledTuningConfig::VertRampSnapStrength, V); },
				0.0, 1.5, 0.05, 2)
		]
		+ SScrollBox::Slot()
		[
			MakeDoubleParamRow(
				TEXT("Jump Height (Ollie)"),
				TEXT("ELI5: How high tapping Space pops you upward. Higher = more hangtime to stack flips, grabs, and cart flips."),
				[TGet]() { return TGet(&CupSled::Core::FSledTuningConfig::OllieUpVelCmPerSec); },
				[TSet](double V) { TSet(&CupSled::Core::FSledTuningConfig::OllieUpVelCmPerSec, V); },
				200.0, 1500.0, 25.0, 0)
		]
		+ SScrollBox::Slot()
		[
			MakeDoubleParamRow(
				TEXT("Air Flip & Spin Speed (x)"),
				TEXT("ELI5: Scales how fast Space + W/S flips, A/D spins, and R barrel rolls wind up in the air — one slider controls all air rotations together (1.0 = default SKATE/THPS pace)."),
				[this]() { const auto* S = OwnerSubsystem.Get(); return IsValid(S) ? (S->GetActiveConfig().AirPitchAccelRad / 14.5) : 1.0; },
				[this](double V)
				{
					if (auto* S = OwnerSubsystem.Get(); IsValid(S))
					{
						auto& T = S->GetMutableProfile().Tuning;
						T.AirPitchAccelRad = 14.5 * V;
						T.AirRollAccelRad = 16.0 * V;
						T.AirYawAccelRad = 12.5 * V;
						T.AirMaxAngSpeedRad = 5.8 * V;
						S->NotifyTuningModified();
					}
				},
				0.4, 2.2, 0.05, 2)
		]
		+ SScrollBox::Slot()
		[
			MakeDoubleParamRow(
				TEXT("Grind Magnetism (cm)"),
				TEXT("ELI5: How close you need to be while holding Ctrl to snap onto pipes, beams, rails, hypertubes, or conveyor belts. Automatically strengthens snap stiffness and lowers min speed too!"),
				[TGet]() { return TGet(&CupSled::Core::FSledTuningConfig::GrindCaptureRadiusCm); },
				[this](double V)
				{
					if (auto* S = OwnerSubsystem.Get(); IsValid(S))
					{
						auto& T = S->GetMutableProfile().Tuning;
						T.GrindCaptureRadiusCm = V;
						T.GrindPositionStiffness = FMath::Clamp(0.20 * V, 12.0, 75.0);
						T.GrindMinEntrySpeedCmPerSec = FMath::Clamp(300.0 - 0.5 * V, T.GrindStallSpeedCmPerSec + 40.0, 400.0);
						S->NotifyTuningModified();
					}
				},
				40.0, 320.0, 5.0, 0)
		]
		+ SScrollBox::Slot()
		[
			MakeDoubleParamRow(
				TEXT("Trick Hold Commitment (s)"),
				TEXT("ELI5: Minimum time a grab or cart flip plays before mouse movement can swap to a different trick. Stops jitter-spam and makes every trick feel deliberate."),
				[TGet]() { return TGet(&CupSled::Core::FSledTuningConfig::TrickMinCommitSec); },
				[TSet](double V) { TSet(&CupSled::Core::FSledTuningConfig::TrickMinCommitSec, V); },
				0.08, 0.70, 0.02, 2)
		]
		+ SScrollBox::Slot()
		[
			MakeDoubleParamRow(
				TEXT("Trick Swap Cooldown (s)"),
				TEXT("ELI5: Brief cooldown pause between consecutive grab/flip swaps so tricks cannot be machine-gun spammed in one tiny hop."),
				[TGet]() { return TGet(&CupSled::Core::FSledTuningConfig::TrickSwapCooldownSec); },
				[TSet](double V) { TSet(&CupSled::Core::FSledTuningConfig::TrickSwapCooldownSec, V); },
				0.0, 0.60, 0.02, 2)
		]
		+ SScrollBox::Slot()
		[
			MakeDoubleParamRow(
				TEXT("Trick Pose Blend-In (s)"),
				TEXT("ELI5: How smoothly the pioneer eases into and out of grab/grind trick poses instead of snapping instantly."),
				[TGet]() { return TGet(&CupSled::Core::FSledTuningConfig::TrickPoseBlendInSec); },
				[TSet](double V) { TSet(&CupSled::Core::FSledTuningConfig::TrickPoseBlendInSec, V); },
				0.06, 0.50, 0.02, 2)
		]
		+ SScrollBox::Slot()
		[
			MakeDoubleParamRow(
				TEXT("Switch Stance Multiplier (x)"),
				TEXT("ELI5: Point multiplier earned on tricks done while riding backward (Switch stance). 1.25 = +25% bonus."),
				[TGet]() { return TGet(&CupSled::Core::FSledTuningConfig::SwitchTrickBonusMultiplier); },
				[TSet](double V) { TSet(&CupSled::Core::FSledTuningConfig::SwitchTrickBonusMultiplier, V); },
				1.0, 2.0, 0.05, 2)
		]
		+ SScrollBox::Slot()
		[
			MakeDoubleParamRow(
				TEXT("Camera Distance (cm)"),
				TEXT("ELI5: Default distance behind the cart (you can also scroll mouse wheel anytime while sledding!)."),
				[TGet]() { return TGet(&CupSled::Core::FSledTuningConfig::CameraArmLengthCm); },
				[TSet](double V) { TSet(&CupSled::Core::FSledTuningConfig::CameraArmLengthCm, V); },
				220.0, 900.0, 10.0, 0)
		]
		+ SScrollBox::Slot()
		[
			MakeBoolParamRow(
				TEXT("Auto-Recenter Chase Camera"),
				TEXT("ELI5: When OFF (default), right-click orbiting keeps the camera where you left it relative to your sled. Press V to snap back behind."),
				[this]() { const auto* S = OwnerSubsystem.Get(); return IsValid(S) && S->GetActiveConfig().bCameraAutoRecenter; },
				[this](bool B) { if (auto* S = OwnerSubsystem.Get(); IsValid(S)) { S->GetMutableProfile().Tuning.bCameraAutoRecenter = B; S->NotifyTuningModified(); } })
		]
		+ SScrollBox::Slot()
		[
			MakeBoolParamRow(
				TEXT("Carry Folded Sled On Foot"),
				TEXT("ELI5: Shows your folded Factory Cart sled in the pioneer's hand while running around on foot."),
				[this]() { const auto* S = OwnerSubsystem.Get(); return IsValid(S) && S->GetActiveConfig().bCarrySledVisualOnFoot; },
				[this](bool B) { if (auto* S = OwnerSubsystem.Get(); IsValid(S)) { S->GetMutableProfile().Tuning.bCarrySledVisualOnFoot = B; S->NotifyTuningModified(); } })
		]
		+ SScrollBox::Slot().Padding(FMargin(0.0f, 6.0f, 0.0f, 2.0f)) [ MakeSectionTitle(TEXT("RULES, CATCH MECHANIC & SOUND")) ]
		+ SScrollBox::Slot()
		[
			MakeBoolParamRow(
				TEXT("Enable Rail / Pipe / Beam Grinds"),
				TEXT("ELI5: Lets you hold Ctrl near pipes, beams, rails, hypertubes, and belts to lock on and grind them."),
				[this]() { const auto* S = OwnerSubsystem.Get(); return IsValid(S) && S->GetActiveConfig().bEnableGrindTestMode; },
				[this](bool B) { if (auto* S = OwnerSubsystem.Get(); IsValid(S)) S->SetGrindTestMode(B); })
		]
		+ SScrollBox::Slot()
		[
			MakeBoolParamRow(
				TEXT("Enable Quarter-Pipe Ramp Snap"),
				TEXT("ELI5: Curves the sled cleanly up steep quarter-pipe walls into straight vertical air unless you hold Shift to step onto the upper deck."),
				[this]() { const auto* S = OwnerSubsystem.Get(); return IsValid(S) && S->GetActiveConfig().bEnableVertRampSnap; },
				[this](bool B) { if (auto* S = OwnerSubsystem.Get(); IsValid(S)) { S->GetMutableProfile().Tuning.bEnableVertRampSnap = B; S->NotifyTuningModified(); } })
		]
		+ SScrollBox::Slot()
		[
			MakeBoolParamRow(
				TEXT("Cart Flip Manual \"Catch\" Mechanic"),
				TEXT("ELI5: Like real skateboarding! When ON, LMB flips the cart freely and you release LMB when it's back upright to catch it (bad timing = wipeout). When OFF, releasing LMB auto-finishes the flip."),
				[this]() { const auto* S = OwnerSubsystem.Get(); return IsValid(S) && S->GetActiveConfig().bEnableFlipCatchMechanic; },
				[this](bool B) { if (auto* S = OwnerSubsystem.Get(); IsValid(S)) { S->GetMutableProfile().Tuning.bEnableFlipCatchMechanic = B; S->NotifyTuningModified(); } })
		]
		+ SScrollBox::Slot()
		[
			MakeDoubleParamRow(
				TEXT("Flip Catch Window (deg)"),
				TEXT("ELI5: How close to upright (in degrees) the spinning cart needs to be when you release LMB to stomp a clean catch. Higher = more forgiving."),
				[TGet]() { return TGet(&CupSled::Core::FSledTuningConfig::FlipCatchToleranceDeg); },
				[TSet](double V) { TSet(&CupSled::Core::FSledTuningConfig::FlipCatchToleranceDeg, V); },
				20.0, 90.0, 5.0, 0)
		]
		+ SScrollBox::Slot()
		[
			MakeBoolParamRow(
				TEXT("Enable Landing & Wipeout Sound Effects"),
				TEXT("ELI5: Plays landing variety cues when you stick landings and the blown-fuse sound on wipeouts (see HUD & Audio tab for full volume & cue toggles)."),
				[this]() { const auto* S = OwnerSubsystem.Get(); return IsValid(S) && S->GetActiveConfig().bEnableTrickAudio; },
				[this](bool B) { if (auto* S = OwnerSubsystem.Get(); IsValid(S)) { S->GetMutableProfile().Tuning.bEnableTrickAudio = B; S->NotifyTuningModified(); } })
		]
		+ SScrollBox::Slot()
		[
			MakeDoubleParamRow(
				TEXT("SFX Volume (%)"),
				TEXT("ELI5: Master loudness for landing, rail grind, and wipeout sound effects (0% = muted, 100% = full volume)."),
				[this]() { const auto* S = OwnerSubsystem.Get(); return IsValid(S) ? (S->GetActiveConfig().SfxVolume * 100.0) : 75.0; },
				[this](double V) { if (auto* S = OwnerSubsystem.Get(); IsValid(S)) { S->GetMutableProfile().Tuning.SfxVolume = FMath::Clamp(V / 100.0, 0.0, 1.0); S->NotifyTuningModified(); } },
				0.0, 100.0, 5.0, 0)
		]
		+ SScrollBox::Slot()
		[
			MakeDoubleParamRow(
				TEXT("Wipeout Ragdoll Duration (s)"),
				TEXT("ELI5: How many seconds your pioneer tumbles around in ragdoll before the cart zips back and remounts you."),
				[TGet]() { return TGet(&CupSled::Core::FSledTuningConfig::WipeoutDurationSec); },
				[TSet](double V) { TSet(&CupSled::Core::FSledTuningConfig::WipeoutDurationSec, V); },
				0.5, 8.0, 0.1, 2)
		]
		+ SScrollBox::Slot()
		[
			MakeDoubleParamRow(
				TEXT("Combo Grace Timer (s)"),
				TEXT("ELI5: How long your combo stays alive between tricks on the ground before banking into your score."),
				[TGet]() { return TGet(&CupSled::Core::FSledTuningConfig::ComboGraceSec); },
				[TSet](double V) { TSet(&CupSled::Core::FSledTuningConfig::ComboGraceSec, V); },
				1.0, 12.0, 0.25, 2)
		]
		+ SScrollBox::Slot()
		[
			MakeBoolParamRow(
				TEXT("Show Debug Probes (Suspension / Velocity)"),
				TEXT("ELI5: Draws green/yellow contact spheres and orange slope arrows under the cart so you can see exactly what the physics engine feels."),
				[this]() { const auto* S = OwnerSubsystem.Get(); return IsValid(S) && S->IsDebugDrawEnabled(); },
				[this](bool B) { if (auto* S = OwnerSubsystem.Get(); IsValid(S)) S->SetDebugDrawEnabled(B); })
		]
		+ SScrollBox::Slot().Padding(FMargin(0.0f, 8.0f, 0.0f, 4.0f))
		[
			SNew(SButton)
			.IsFocusable(false)
			.HAlign(HAlign_Center)
			.ButtonColorAndOpacity_Lambda([this]() { return bShowAdvancedPhysics ? FSlateColor(kBtnActive) : FSlateColor(kBtnInactive); })
			.ContentPadding(FMargin(8.0f, 5.0f))
			.OnClicked_Lambda([this]()
			{
				bShowAdvancedPhysics = !bShowAdvancedPhysics;
				return FReply::Handled();
			})
			[
				SNew(STextBlock)
				.Font(BtnFont)
				.ColorAndOpacity(FLinearColor::White)
				.Text_Lambda([this]()
				{
					return bShowAdvancedPhysics
						? INVTEXT("Hide Advanced Physics & Camera Knobs")
						: INVTEXT("Show Advanced Physics & Camera Knobs");
				})
			]
		]
		+ SScrollBox::Slot()
		[
			SNew(SVerticalBox)
			.Visibility_Lambda([this]() { return bShowAdvancedPhysics ? EVisibility::Visible : EVisibility::Collapsed; })
			+ SVerticalBox::Slot().Padding(FMargin(0.0f, 4.0f, 0.0f, 2.0f)) [ MakeSectionTitle(TEXT("ADVANCED: SPEED, BLADE MODE & CAMERA")) ]
			+ SVerticalBox::Slot()
			[
				MakeBoolParamRow(
					TEXT("Preview Lean Angle While Parked"),
					TEXT("ELI5: Freezes the cart tilted on its side while parked so you can inspect your blade carve lean angle."),
					[this]() { const auto* S = OwnerSubsystem.Get(); return IsValid(S) && S->IsLivePreviewBankEnabled(); },
					[this](bool B) { if (auto* S = OwnerSubsystem.Get(); IsValid(S)) S->SetLivePreviewBank(B, S->GetLivePreviewBankDeg()); })
			]
			+ SVerticalBox::Slot()
			[
				MakeDoubleParamRow(
					TEXT("Parked Lean Test Angle (deg)"),
					TEXT("ELI5: Sets the test tilt angle when Preview Lean is checked."),
					[this]() { const auto* S = OwnerSubsystem.Get(); return IsValid(S) ? S->GetLivePreviewBankDeg() : 0.0; },
					[this](double V) { if (auto* S = OwnerSubsystem.Get(); IsValid(S)) S->SetLivePreviewBank(S->IsLivePreviewBankEnabled(), static_cast<float>(V)); },
					-75.0, 75.0, 1.0, 1)
			]
			+ SVerticalBox::Slot() [ MakeDoubleParamRow(TEXT("Flat-Ground Push Strength"), TEXT("ELI5: How hard W pushes from a standstill."), [TGet]() { return TGet(&CupSled::Core::FSledTuningConfig::FlatPushAccelCmPerSec2); }, [TSet](double V) { TSet(&CupSled::Core::FSledTuningConfig::FlatPushAccelCmPerSec2, V); }, 0.0, 5000.0, 50.0, 0) ]
			+ SVerticalBox::Slot() [ MakeDoubleParamRow(TEXT("Snow Glide Resistance"), TEXT("ELI5: How much flat snow slows you down when coasting. Lower = longer glide."), [TGet]() { return TGet(&CupSled::Core::FSledTuningConfig::GlideFrictionCoeff); }, [TSet](double V) { TSet(&CupSled::Core::FSledTuningConfig::GlideFrictionCoeff, V); }, 0.0, 0.5, 0.001, 4) ]
			+ SVerticalBox::Slot() [ MakeDoubleParamRow(TEXT("High-Speed Wind Resistance"), TEXT("ELI5: Air drag that caps top speed cleanly without hitting an invisible wall."), [TGet]() { return TGet(&CupSled::Core::FSledTuningConfig::AeroDragCoeff); }, [TSet](double V) { TSet(&CupSled::Core::FSledTuningConfig::AeroDragCoeff, V); }, 0.0, 0.01, 0.000002, 6) ]
			+ SVerticalBox::Slot() [ MakeDoubleParamRow(TEXT("Tuck Drag Cut (W / Shift Held)"), TEXT("ELI5: Lower number = crouching forward with W or Shift cuts air drag more."), [TGet]() { return TGet(&CupSled::Core::FSledTuningConfig::TuckDragScale); }, [TSet](double V) { TSet(&CupSled::Core::FSledTuningConfig::TuckDragScale, V); }, 0.1, 1.0, 0.01, 2) ]
			+ SVerticalBox::Slot() [ MakeDoubleParamRow(TEXT("Shift Lean Slope Speed Bonus"), TEXT("ELI5: Extra downhill gravity speed boost earned while holding Shift."), [TGet]() { return TGet(&CupSled::Core::FSledTuningConfig::LeanSlopeBoostBonus); }, [TSet](double V) { TSet(&CupSled::Core::FSledTuningConfig::LeanSlopeBoostBonus, V); }, 0.0, 1.2, 0.02, 2) ]
			+ SVerticalBox::Slot() [ MakeDoubleParamRow(TEXT("Shift Hump Stomp Downforce (cm/s2)"), TEXT("ELI5: How strongly holding Shift pushes the board back down after cresting small humps (cancelled whenever you tap Space)."), [TGet]() { return TGet(&CupSled::Core::FSledTuningConfig::LeanAirStompAccelCmPerSec2); }, [TSet](double V) { TSet(&CupSled::Core::FSledTuningConfig::LeanAirStompAccelCmPerSec2, V); }, 0.0, 3500.0, 50.0, 0) ]
			+ SVerticalBox::Slot() [ MakeDoubleParamRow(TEXT("Blade Carve Speed Bonus"), TEXT("ELI5: Extra downhill gravity pull you earn while carving deep on your edge."), [TGet]() { return TGet(&CupSled::Core::FSledTuningConfig::BladeSlopeBoostBonus); }, [TSet](double V) { TSet(&CupSled::Core::FSledTuningConfig::BladeSlopeBoostBonus, V); }, 0.0, 2.0, 0.05, 2) ]
			+ SVerticalBox::Slot() [ MakeDoubleParamRow(TEXT("Blade Carve Drag Cut"), TEXT("ELI5: How much leaning onto your blade slices wind resistance (lower = faster)."), [TGet]() { return TGet(&CupSled::Core::FSledTuningConfig::BladeDragScale); }, [TSet](double V) { TSet(&CupSled::Core::FSledTuningConfig::BladeDragScale, V); }, 0.1, 1.0, 0.01, 2) ]
			+ SVerticalBox::Slot() [ MakeDoubleParamRow(TEXT("Blade Deep Lean Angle (deg)"), TEXT("ELI5: Maximum side tilt angle when carving hard at speed."), [TGet]() { return TGet(&CupSled::Core::FSledTuningConfig::BladeVisualBankMaxDeg); }, [TSet](double V) { TSet(&CupSled::Core::FSledTuningConfig::BladeVisualBankMaxDeg, V); }, 10.0, 68.0, 1.0, 1) ]
			+ SVerticalBox::Slot() [ MakeDoubleParamRow(TEXT("Blade S-Turn Bridge (s)"), TEXT("ELI5: Keeps your Blade speed boost alive briefly while switching edges left-to-right."), [TGet]() { return TGet(&CupSled::Core::FSledTuningConfig::BladeSustainSec); }, [TSet](double V) { TSet(&CupSled::Core::FSledTuningConfig::BladeSustainSec, V); }, 0.05, 2.5, 0.05, 2) ]
			+ SVerticalBox::Slot() [ MakeDoubleParamRow(TEXT("Sideways Snow Grip Peak"), TEXT("ELI5: Sideways bite force during carves (controls drift vs rails)."), [TGet]() { return TGet(&CupSled::Core::FSledTuningConfig::CarveLateralGripPeakCmPerSec2); }, [TSet](double V) { TSet(&CupSled::Core::FSledTuningConfig::CarveLateralGripPeakCmPerSec2, V); }, 50.0, 15000.0, 100.0, 0) ]
			+ SVerticalBox::Slot() [ MakeDoubleParamRow(TEXT("Reverse Top Speed (cm/s)"), TEXT("ELI5: How fast S backs you up from a stop."), [TGet]() { return TGet(&CupSled::Core::FSledTuningConfig::ReverseMaxSpeedCmPerSec); }, [TSet](double V) { TSet(&CupSled::Core::FSledTuningConfig::ReverseMaxSpeedCmPerSec, V); }, 50.0, 2000.0, 25.0, 0) ]
			+ SVerticalBox::Slot().Padding(FMargin(0.0f, 4.0f, 0.0f, 2.0f)) [ MakeSectionTitle(TEXT("ADVANCED: SUSPENSION, AIR & GRIND DETAILS")) ]
			+ SVerticalBox::Slot() [ MakeDoubleParamRow(TEXT("Ride Hover Height (cm)"), TEXT("ELI5: How high above foundations the sled hovers."), [TGet]() { return TGet(&CupSled::Core::FSledTuningConfig::RestHeightCm); }, [TSet](double V) { TSet(&CupSled::Core::FSledTuningConfig::RestHeightCm, V); }, 15.0, 120.0, 1.0, 1) ]
			+ SVerticalBox::Slot() [ MakeDoubleParamRow(TEXT("Suspension Spring Force"), TEXT("ELI5: Stiffness pushing you off the ground (too high makes small bumps bouncy)."), [TGet]() { return TGet(&CupSled::Core::FSledTuningConfig::SpringStiffness); }, [TSet](double V) { TSet(&CupSled::Core::FSledTuningConfig::SpringStiffness, V); }, 5.0, 200.0, 1.0, 1) ]
			+ SVerticalBox::Slot() [ MakeDoubleParamRow(TEXT("Shock Absorber Damping"), TEXT("ELI5: Soaks up vertical bounce when landing jumps or rolling over humps."), [TGet]() { return TGet(&CupSled::Core::FSledTuningConfig::SpringDamping); }, [TSet](double V) { TSet(&CupSled::Core::FSledTuningConfig::SpringDamping, V); }, 0.5, 60.0, 0.5, 2) ]
			+ SVerticalBox::Slot() [ MakeDoubleParamRow(TEXT("Ledge Coyote Jump Window (s)"), TEXT("ELI5: Tiny grace time after riding off a ledge where Space still lets you Ollie."), [TGet]() { return TGet(&CupSled::Core::FSledTuningConfig::CoyoteTimeSec); }, [TSet](double V) { TSet(&CupSled::Core::FSledTuningConfig::CoyoteTimeSec, V); }, 0.0, 0.5, 0.01, 2) ]
			+ SVerticalBox::Slot() [ MakeDoubleParamRow(TEXT("Air Auto-Level Strength"), TEXT("ELI5: How strongly the cart self-rights upright when you let go of Space in air."), [TGet]() { return TGet(&CupSled::Core::FSledTuningConfig::AirAutoLevelStiffness); }, [TSet](double V) { TSet(&CupSled::Core::FSledTuningConfig::AirAutoLevelStiffness, V); }, 0.0, 60.0, 0.5, 2) ]
			+ SVerticalBox::Slot() [ MakeDoubleParamRow(TEXT("Camera Follow Height (cm)"), TEXT("ELI5: How high above the cart the camera aims."), [TGet]() { return TGet(&CupSled::Core::FSledTuningConfig::CameraPivotHeightCm); }, [TSet](double V) { TSet(&CupSled::Core::FSledTuningConfig::CameraPivotHeightCm, V); }, 20.0, 300.0, 5.0, 0) ]
			+ SVerticalBox::Slot() [ MakeDoubleParamRow(TEXT("Camera Default Pitch (deg)"), TEXT("ELI5: Resting downward tilt of the follow camera."), [TGet]() { return TGet(&CupSled::Core::FSledTuningConfig::CameraDefaultPitchDeg); }, [TSet](double V) { TSet(&CupSled::Core::FSledTuningConfig::CameraDefaultPitchDeg, V); }, -45.0, 15.0, 1.0, 1) ]
			+ SVerticalBox::Slot() [ MakeDoubleParamRow(TEXT("Camera Follow Turn Speed (s)"), TEXT("ELI5: Lower = camera whips behind your direction faster when carving."), [TGet]() { return TGet(&CupSled::Core::FSledTuningConfig::CameraFollowYawTauSec); }, [TSet](double V) { TSet(&CupSled::Core::FSledTuningConfig::CameraFollowYawTauSec, V); }, 0.01, 2.0, 0.01, 2) ]
			+ SVerticalBox::Slot() [ MakeDoubleParamRow(TEXT("Camera Base FOV (deg)"), TEXT("ELI5: Resting field of view before speed zoom kicks in."), [TGet]() { return TGet(&CupSled::Core::FSledTuningConfig::CameraBaseFovDeg); }, [TSet](double V) { TSet(&CupSled::Core::FSledTuningConfig::CameraBaseFovDeg, V); }, 60.0, 120.0, 1.0, 1) ]
			+ SVerticalBox::Slot() [ MakeDoubleParamRow(TEXT("Camera Max Speed FOV Bonus"), TEXT("ELI5: Extra wide-angle FOV added at high speed."), [TGet]() { return TGet(&CupSled::Core::FSledTuningConfig::CameraMaxFovBonusDeg); }, [TSet](double V) { TSet(&CupSled::Core::FSledTuningConfig::CameraMaxFovBonusDeg, V); }, 0.0, 35.0, 0.5, 1) ]
			+ SVerticalBox::Slot() [ MakeDoubleParamRow(TEXT("Grind Rail Height Offset (cm)"), TEXT("ELI5: How high the sled rides above pipes/beams/tubes/belts."), [TGet]() { return TGet(&CupSled::Core::FSledTuningConfig::GrindHeightOffsetCm); }, [TSet](double V) { TSet(&CupSled::Core::FSledTuningConfig::GrindHeightOffsetCm, V); }, 10.0, 150.0, 2.0, 1) ]
			+ SVerticalBox::Slot() [ MakeDoubleParamRow(TEXT("Train Track Grind Height (cm)"), TEXT("ELI5: Clearance above top steel rail edges on train tracks so Pioneer stays crisp on top."), [TGet]() { return TGet(&CupSled::Core::FSledTuningConfig::RailroadGrindClearanceCm); }, [TSet](double V) { TSet(&CupSled::Core::FSledTuningConfig::RailroadGrindClearanceCm, V); }, 0.0, 120.0, 2.0, 1) ]
			+ SVerticalBox::Slot() [ MakeDoubleParamRow(TEXT("Flat/Uphill Grind Drag (cm/s^2)"), TEXT("ELI5: Extra friction on flat or uphill rails so flat loops lose speed and boot you off."), [TGet]() { return TGet(&CupSled::Core::FSledTuningConfig::GrindFlatFrictionDecelCmPerSec2); }, [TSet](double V) { TSet(&CupSled::Core::FSledTuningConfig::GrindFlatFrictionDecelCmPerSec2, V); }, 40.0, 1200.0, 10.0, 0) ]
			+ SVerticalBox::Slot() [ MakeDoubleParamRow(TEXT("Grind Stall Drop Speed (cm/s)"), TEXT("ELI5: If you slow down below this on a grind, you drop off the rail."), [TGet]() { return TGet(&CupSled::Core::FSledTuningConfig::GrindStallSpeedCmPerSec); }, [TSet](double V) { TSet(&CupSled::Core::FSledTuningConfig::GrindStallSpeedCmPerSec, V); }, 10.0, 1000.0, 10.0, 0) ]
			+ SVerticalBox::Slot() [ MakeDoubleParamRow(TEXT("Grind Ollie Jump Up (cm/s)"), TEXT("ELI5: Upward pop height when pressing Space to jump off a grind."), [TGet]() { return TGet(&CupSled::Core::FSledTuningConfig::GrindOllieUpVelCmPerSec); }, [TSet](double V) { TSet(&CupSled::Core::FSledTuningConfig::GrindOllieUpVelCmPerSec, V); }, 100.0, 1800.0, 20.0, 0) ]
			+ SVerticalBox::Slot() [ MakeDoubleParamRow(TEXT("Grind Ctrl-Release Hop (cm/s)"), TEXT("ELI5: Gentle hop when you simply let go of Ctrl on a grind."), [TGet]() { return TGet(&CupSled::Core::FSledTuningConfig::GrindReleaseHopUpVelCmPerSec); }, [TSet](double V) { TSet(&CupSled::Core::FSledTuningConfig::GrindReleaseHopUpVelCmPerSec, V); }, 50.0, 1000.0, 15.0, 0) ]
			+ SVerticalBox::Slot() [ MakeDoubleParamRow(TEXT("Grind Lock Stiffness"), TEXT("ELI5: How tightly the cart stays magnetized onto curves and tight bends while grinding."), [TGet]() { return TGet(&CupSled::Core::FSledTuningConfig::GrindPositionStiffness); }, [TSet](double V) { TSet(&CupSled::Core::FSledTuningConfig::GrindPositionStiffness, V); }, 6.0, 90.0, 1.0, 1) ]
		];
}

TSharedRef<SWidget> SCupSledLiveEditor::BuildCartFlipsTab()
{
	const FSlateFontInfo SmallBold = FCoreStyle::GetDefaultFontStyle("Bold", 9);
	const FSlateFontInfo RegularFont = FCoreStyle::GetDefaultFontStyle("Regular", 10);

	TSharedRef<SVerticalBox> FlipGrid = SNew(SVerticalBox);
	for (int32 R = 0; R < 3; ++R)
	{
		TSharedRef<SHorizontalBox> Row = SNew(SHorizontalBox);
		for (int32 C = 0; C < 3; ++C)
		{
			const CupSled::Core::EMouseDir8 SlotDir = kCompassGridOrder[R * 3 + C].Dir;
			const TCHAR* DirShort = kCompassGridOrder[R * 3 + C].ShortLabel;
			Row->AddSlot().FillWidth(1.0f).Padding(FMargin(2.0f))
			[
				SNew(SButton)
				.IsFocusable(false)
				.HAlign(HAlign_Center)
				.ContentPadding(FMargin(4.0f, 5.0f))
				.ButtonColorAndOpacity_Lambda([this, SlotDir]()
				{
					const UCupSledSubsystem* Sub = OwnerSubsystem.Get();
					if (IsValid(Sub))
					{
						if (const auto* F = CupSled::Core::FindCartFlipTrickByDir(Sub->GetActiveProfile().Tricks, SlotDir))
						{
							if (F->Id == SelectedCartFlipId)
							{
								return FSlateColor(kBtnActive);
							}
						}
					}
					return FSlateColor(kBtnInactive);
				})
				.OnClicked_Lambda([this, SlotDir]()
				{
					if (UCupSledSubsystem* Sub = OwnerSubsystem.Get(); IsValid(Sub))
					{
						if (const auto* F = CupSled::Core::FindCartFlipTrickByDir(Sub->GetActiveProfile().Tricks, SlotDir))
						{
							SelectedCartFlipId = F->Id;
							SyncDynamicWidgets();
						}
					}
					return FReply::Handled();
				})
				[
					SNew(STextBlock)
					.Font(SmallBold)
					.ColorAndOpacity(FLinearColor::White)
					.Text_Lambda([this, SlotDir, DirShort]()
					{
						const UCupSledSubsystem* Sub = OwnerSubsystem.Get();
						if (IsValid(Sub))
						{
							if (const auto* F = CupSled::Core::FindCartFlipTrickByDir(Sub->GetActiveProfile().Tricks, SlotDir))
							{
								const FString NameStr = UTF8_TO_TCHAR(F->Name.c_str());
								return FText::FromString(FString::Printf(TEXT("[%s] %s"), DirShort, NameStr.IsEmpty() ? TEXT("<None>") : *NameStr.Left(12)));
							}
						}
						return FText::FromString(DirShort);
					})
				]
			];
		}
		FlipGrid->AddSlot().AutoHeight()[Row];
	}

	TSharedRef<SHorizontalBox> SwapDirRow = SNew(SHorizontalBox);
	for (const FDirSlotMeta& Meta : kCompassGridOrder)
	{
		const CupSled::Core::EMouseDir8 TargetDir = Meta.Dir;
		SwapDirRow->AddSlot().FillWidth(1.0f).Padding(FMargin(1.0f))
		[
			SNew(SButton)
			.IsFocusable(false)
			.HAlign(HAlign_Center)
			.ContentPadding(FMargin(2.0f, 3.0f))
			.ButtonColorAndOpacity_Lambda([this, TargetDir]()
			{
				const auto* F = GetSelectedCartFlip();
				return (F && F->Dir == TargetDir) ? FSlateColor(kBtnGreen) : FSlateColor(kBtnInactive);
			})
			.OnClicked_Lambda([this, TargetDir]()
			{
				if (UCupSledSubsystem* Sub = OwnerSubsystem.Get(); IsValid(Sub))
				{
					CupSled::Core::SwapCartFlipTrickDir(Sub->GetMutableProfile().Tricks, SelectedCartFlipId, TargetDir);
					NotifyTrickOrProfileEdited();
				}
				return FReply::Handled();
			})
			[
				SNew(STextBlock).Font(SmallBold).ColorAndOpacity(FLinearColor::White).Text(FText::FromString(Meta.ShortLabel))
			]
		];
	}

	TSharedRef<SWidget> CartFlipPoseRow = MakePosePickerRow(2, CartFlipPoseCombo,
	                                                        [this](CupSled::Core::EPioneerPoseId NewPose)
	                                                        {
		                                                        if (auto* C = GetSelectedCartFlip())
		                                                        {
			                                                        C->Pose = NewPose;
			                                                        NotifyTrickOrProfileEdited();
		                                                        }
	                                                        });

	return SNew(SScrollBox)
		+ SScrollBox::Slot().Padding(FMargin(0.0f, 0.0f, 0.0f, 6.0f)) [ MakeLivePreviewBar(2) ]
		+ SScrollBox::Slot().Padding(FMargin(0.0f, 2.0f)) [ MakeSectionTitle(TEXT("CART FLIPS (LMB CLICK + MOUSE DIR -> RELEASE UPRIGHT TO CATCH)")) ]
		+ SScrollBox::Slot().Padding(FMargin(0.0f, 3.0f)) [ FlipGrid ]
		+ SScrollBox::Slot().Padding(FMargin(0.0f, 4.0f, 0.0f, 2.0f)) [ MakeSectionTitle(TEXT("SELECTED CART FLIP SETTINGS")) ]
		+ SScrollBox::Slot().Padding(FMargin(0.0f, 2.0f))
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(FMargin(2.0f, 0.0f, 8.0f, 0.0f))
			[
				SNew(STextBlock).Font(RegularFont).ColorAndOpacity(kTextPrimary).Text(INVTEXT("Trick Name"))
			]
			+ SHorizontalBox::Slot().FillWidth(1.0f)
			[
				SAssignNew(CartFlipNameBox, SEditableTextBox)
				.Font(RegularFont)
				.ClearKeyboardFocusOnCommit(true)
				.RevertTextOnEscape(true)
				.OnTextChanged_Lambda([this](const FText& NewText)
				{
					if (auto* C = GetSelectedCartFlip())
					{
						const FTCHARToUTF8 Utf8(*NewText.ToString());
						C->Name.assign(Utf8.Get(), Utf8.Length());
						NotifyTrickOrProfileEdited();
					}
				})
				.OnTextCommitted_Lambda([](const FText&, ETextCommit::Type)
				{
					if (FSlateApplication::IsInitialized())
					{
						FSlateApplication::Get().SetAllUserFocusToGameViewport();
					}
				})
			]
		]
		+ SScrollBox::Slot()
		[
			MakeDoubleParamRow(
				TEXT("Base Points"),
				TEXT("ELI5: Points awarded for catching 1 rotation (doubles/triples multiply this + add a +100 Clean Catch bonus!)."),
				[this]() { const auto* C = GetSelectedCartFlip(); return C ? static_cast<double>(C->Points) : 0.0; },
				[this](double V) { if (auto* C = GetSelectedCartFlip()) { C->Points = FMath::Clamp(static_cast<int32>(FMath::RoundToInt(V)), 0, 100000); NotifyTrickOrProfileEdited(); } },
				0.0, 100000.0, 25.0, 0)
		]
		+ SScrollBox::Slot()
		[
			MakeDoubleParamRow(
				TEXT("Pitch Spin Speed (deg/s)"),
				TEXT("ELI5: Nose-forward/back spin speed (used by Impossible, Hardflip, and Inward Heelflip)."),
				[this]() { const auto* C = GetSelectedCartFlip(); return C ? C->SpinRateDegPerSec.X : 0.0; },
				[this](double V) { if (auto* C = GetSelectedCartFlip()) { C->SpinRateDegPerSec.X = V; NotifyTrickOrProfileEdited(); } },
				-1800.0, 1800.0, 30.0, 0)
		]
		+ SScrollBox::Slot()
		[
			MakeDoubleParamRow(
				TEXT("Yaw Shuv-It Spin (deg/s)"),
				TEXT("ELI5: Flat helicopter spin speed underneath you (used by Pop Shuv-It and 360 Flip)."),
				[this]() { const auto* C = GetSelectedCartFlip(); return C ? C->SpinRateDegPerSec.Y : 0.0; },
				[this](double V) { if (auto* C = GetSelectedCartFlip()) { C->SpinRateDegPerSec.Y = V; NotifyTrickOrProfileEdited(); } },
				-1800.0, 1800.0, 30.0, 0)
		]
		+ SScrollBox::Slot()
		[
			MakeDoubleParamRow(
				TEXT("Roll Kickflip Spin (deg/s)"),
				TEXT("ELI5: Barrel flip speed along the cart length (positive = Kickflip, negative = Heelflip)."),
				[this]() { const auto* C = GetSelectedCartFlip(); return C ? C->SpinRateDegPerSec.Z : 0.0; },
				[this](double V) { if (auto* C = GetSelectedCartFlip()) { C->SpinRateDegPerSec.Z = V; NotifyTrickOrProfileEdited(); } },
				-1800.0, 1800.0, 30.0, 0)
		]
		+ SScrollBox::Slot()
		[
			MakeDoubleParamRow(
				TEXT("Pop Separation Height (cm)"),
				TEXT("ELI5: How far the spinning cart drops below your pioneer's feet during the flip."),
				[this]() { const auto* C = GetSelectedCartFlip(); return C ? C->PopHeightCm : 24.0; },
				[this](double V) { if (auto* C = GetSelectedCartFlip()) { C->PopHeightCm = V; NotifyTrickOrProfileEdited(); } },
				0.0, 90.0, 2.0, 1)
		]
		+ SScrollBox::Slot().Padding(FMargin(0.0f, 3.0f))
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(2.0f, 0.0f, 0.0f, 2.0f))
			[
				SNew(STextBlock).Font(RegularFont).ColorAndOpacity(kTextMuted).Text(INVTEXT("Swap Mouse Direction Slot (1:1):"))
			]
			+ SVerticalBox::Slot().AutoHeight() [ SwapDirRow ]
		]
		+ SScrollBox::Slot().Padding(FMargin(0.0f, 4.0f, 0.0f, 4.0f))
		[
			CartFlipPoseRow
		];
}

TSharedRef<SWidget> SCupSledLiveEditor::BuildAirGrabsTab()
{
	const FSlateFontInfo SmallBold = FCoreStyle::GetDefaultFontStyle("Bold", 9);
	const FSlateFontInfo RegularFont = FCoreStyle::GetDefaultFontStyle("Regular", 10);

	TSharedRef<SVerticalBox> CompassGrid = SNew(SVerticalBox);
	for (int32 R = 0; R < 3; ++R)
	{
		TSharedRef<SHorizontalBox> Row = SNew(SHorizontalBox);
		for (int32 C = 0; C < 3; ++C)
		{
			const CupSled::Core::EMouseDir8 SlotDir = kCompassGridOrder[R * 3 + C].Dir;
			const TCHAR* DirShort = kCompassGridOrder[R * 3 + C].ShortLabel;
			Row->AddSlot().FillWidth(1.0f).Padding(FMargin(2.0f))
			[
				SNew(SButton)
				.IsFocusable(false)
				.HAlign(HAlign_Center)
				.ContentPadding(FMargin(4.0f, 5.0f))
				.ButtonColorAndOpacity_Lambda([this, SlotDir]()
				{
					const UCupSledSubsystem* Sub = OwnerSubsystem.Get();
					if (IsValid(Sub))
					{
						if (const auto* G = CupSled::Core::FindGrabTrickByDir(Sub->GetActiveProfile().Tricks, SlotDir))
						{
							if (G->Id == SelectedGrabId)
							{
								return FSlateColor(kBtnActive);
							}
						}
					}
					return FSlateColor(kBtnInactive);
				})
				.OnClicked_Lambda([this, SlotDir]()
				{
					if (UCupSledSubsystem* Sub = OwnerSubsystem.Get(); IsValid(Sub))
					{
						if (const auto* G = CupSled::Core::FindGrabTrickByDir(Sub->GetActiveProfile().Tricks, SlotDir))
						{
							SelectedGrabId = G->Id;
							SyncDynamicWidgets();
						}
					}
					return FReply::Handled();
				})
				[
					SNew(STextBlock)
					.Font(SmallBold)
					.ColorAndOpacity(FLinearColor::White)
					.Text_Lambda([this, SlotDir, DirShort]()
					{
						const UCupSledSubsystem* Sub = OwnerSubsystem.Get();
						if (IsValid(Sub))
						{
							if (const auto* G = CupSled::Core::FindGrabTrickByDir(Sub->GetActiveProfile().Tricks, SlotDir))
							{
								const FString NameStr = UTF8_TO_TCHAR(G->Name.c_str());
								return FText::FromString(FString::Printf(TEXT("[%s] %s"), DirShort, NameStr.IsEmpty() ? TEXT("<Vanilla>") : *NameStr.Left(12)));
							}
						}
						return FText::FromString(DirShort);
					})
				]
			];
		}
		CompassGrid->AddSlot().AutoHeight()[Row];
	}

	TSharedRef<SHorizontalBox> SwapDirRow = SNew(SHorizontalBox);
	for (const FDirSlotMeta& Meta : kCompassGridOrder)
	{
		const CupSled::Core::EMouseDir8 TargetDir = Meta.Dir;
		SwapDirRow->AddSlot().FillWidth(1.0f).Padding(FMargin(1.0f))
		[
			SNew(SButton)
			.IsFocusable(false)
			.HAlign(HAlign_Center)
			.ContentPadding(FMargin(2.0f, 3.0f))
			.ButtonColorAndOpacity_Lambda([this, TargetDir]()
			{
				const auto* G = GetSelectedGrab();
				return (G && G->Dir == TargetDir) ? FSlateColor(kBtnGreen) : FSlateColor(kBtnInactive);
			})
			.OnClicked_Lambda([this, TargetDir]()
			{
				if (UCupSledSubsystem* Sub = OwnerSubsystem.Get(); IsValid(Sub))
				{
					CupSled::Core::SwapGrabTrickDir(Sub->GetMutableProfile().Tricks, SelectedGrabId, TargetDir);
					NotifyTrickOrProfileEdited();
				}
				return FReply::Handled();
			})
			[
				SNew(STextBlock).Font(SmallBold).ColorAndOpacity(FLinearColor::White).Text(FText::FromString(Meta.ShortLabel))
			]
		];
	}

	TSharedRef<SWidget> GrabPoseRow = MakePosePickerRow(0, GrabPoseCombo,
	                                                    [this](CupSled::Core::EPioneerPoseId NewPose)
	                                                    {
		                                                    if (auto* G = GetSelectedGrab())
		                                                    {
			                                                    G->Visual.Pose = NewPose;
			                                                    NotifyTrickOrProfileEdited();
		                                                    }
	                                                    });

	return SNew(SScrollBox)
		+ SScrollBox::Slot().Padding(FMargin(0.0f, 0.0f, 0.0f, 6.0f)) [ MakeLivePreviewBar(0) ]
		+ SScrollBox::Slot().Padding(FMargin(0.0f, 2.0f)) [ MakeSectionTitle(TEXT("AIR GRABS (HOLD C + MOUSE DIRECTION — NO CLICK NEEDED)")) ]
		+ SScrollBox::Slot().Padding(FMargin(0.0f, 3.0f)) [ CompassGrid ]
		+ SScrollBox::Slot().Padding(FMargin(0.0f, 4.0f, 0.0f, 2.0f)) [ MakeSectionTitle(TEXT("SELECTED GRAB SETTINGS")) ]
		+ SScrollBox::Slot().Padding(FMargin(0.0f, 2.0f))
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(FMargin(2.0f, 0.0f, 8.0f, 0.0f))
			[
				SNew(STextBlock).Font(RegularFont).ColorAndOpacity(kTextPrimary).Text(INVTEXT("Trick Name"))
			]
			+ SHorizontalBox::Slot().FillWidth(1.0f)
			[
				SAssignNew(GrabNameBox, SEditableTextBox)
				.Font(RegularFont)
				.ClearKeyboardFocusOnCommit(true)
				.RevertTextOnEscape(true)
				.OnTextChanged_Lambda([this](const FText& NewText)
				{
					if (auto* G = GetSelectedGrab())
					{
						const FTCHARToUTF8 Utf8(*NewText.ToString());
						G->Name.assign(Utf8.Get(), Utf8.Length());
						NotifyTrickOrProfileEdited();
					}
				})
				.OnTextCommitted_Lambda([](const FText&, ETextCommit::Type)
				{
					if (FSlateApplication::IsInitialized())
					{
						FSlateApplication::Get().SetAllUserFocusToGameViewport();
					}
				})
			]
		]
		+ SScrollBox::Slot()
		[
			MakeDoubleParamRow(
				TEXT("Trick Points"),
				TEXT("ELI5: Base score awarded for holding this grab trick past the commitment window."),
				[this]() { const auto* G = GetSelectedGrab(); return G ? static_cast<double>(G->Points) : 0.0; },
				[this](double V) { if (auto* G = GetSelectedGrab()) { G->Points = FMath::Clamp(static_cast<int32>(FMath::RoundToInt(V)), 0, 100000); NotifyTrickOrProfileEdited(); } },
				0.0, 100000.0, 25.0, 0)
		]
		+ SScrollBox::Slot().Padding(FMargin(0.0f, 3.0f))
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(2.0f, 0.0f, 0.0f, 2.0f))
			[
				SNew(STextBlock).Font(RegularFont).ColorAndOpacity(kTextMuted).Text(INVTEXT("Swap Mouse Direction Slot (1:1):"))
			]
			+ SVerticalBox::Slot().AutoHeight() [ SwapDirRow ]
		]
		+ SScrollBox::Slot().Padding(FMargin(0.0f, 4.0f, 0.0f, 4.0f))
		[
			GrabPoseRow
		]
		+ SScrollBox::Slot().Padding(FMargin(0.0f, 2.0f))
		[
			MakeTrickVisualRows([this]() { auto* G = GetSelectedGrab(); return G ? &G->Visual : nullptr; })
		];
}

TSharedRef<SWidget> SCupSledLiveEditor::BuildGrindsModsTab()
{
	const FSlateFontInfo SmallBold = FCoreStyle::GetDefaultFontStyle("Bold", 9);
	const FSlateFontInfo RegularFont = FCoreStyle::GetDefaultFontStyle("Regular", 10);

	TSharedRef<SVerticalBox> GrindGrid = SNew(SVerticalBox);
	for (int32 R = 0; R < 3; ++R)
	{
		TSharedRef<SHorizontalBox> Row = SNew(SHorizontalBox);
		for (int32 C = 0; C < 3; ++C)
		{
			const CupSled::Core::EGrindDir9 SlotDir = kGrindGridOrder[R * 3 + C].Dir;
			const TCHAR* DirShort = kGrindGridOrder[R * 3 + C].ShortLabel;
			Row->AddSlot().FillWidth(1.0f).Padding(FMargin(2.0f))
			[
				SNew(SButton)
				.IsFocusable(false)
				.HAlign(HAlign_Center)
				.ContentPadding(FMargin(4.0f, 5.0f))
				.ButtonColorAndOpacity_Lambda([this, SlotDir]()
				{
					const UCupSledSubsystem* Sub = OwnerSubsystem.Get();
					if (IsValid(Sub))
					{
						if (const auto* G = CupSled::Core::FindGrindTrickByDir(Sub->GetActiveProfile().Tricks, SlotDir))
						{
							if (G->Id == SelectedGrindId)
							{
								return FSlateColor(kBtnActive);
							}
						}
					}
					return FSlateColor(kBtnInactive);
				})
				.OnClicked_Lambda([this, SlotDir]()
				{
					if (UCupSledSubsystem* Sub = OwnerSubsystem.Get(); IsValid(Sub))
					{
						if (const auto* G = CupSled::Core::FindGrindTrickByDir(Sub->GetActiveProfile().Tricks, SlotDir))
						{
							SelectedGrindId = G->Id;
							SyncDynamicWidgets();
						}
					}
					return FReply::Handled();
				})
				[
					SNew(STextBlock)
					.Font(SmallBold)
					.ColorAndOpacity(FLinearColor::White)
					.Text_Lambda([this, SlotDir, DirShort]()
					{
						const UCupSledSubsystem* Sub = OwnerSubsystem.Get();
						if (IsValid(Sub))
						{
							if (const auto* G = CupSled::Core::FindGrindTrickByDir(Sub->GetActiveProfile().Tricks, SlotDir))
							{
								const FString NameStr = UTF8_TO_TCHAR(G->Name.c_str());
								return FText::FromString(FString::Printf(TEXT("[%s] %s"), DirShort, NameStr.IsEmpty() ? TEXT("<Basic>") : *NameStr.Left(11)));
							}
						}
						return FText::FromString(DirShort);
					})
				]
			];
		}
		GrindGrid->AddSlot().AutoHeight()[Row];
	}

	TSharedRef<SHorizontalBox> SwapDirRow = SNew(SHorizontalBox);
	for (const FGrindSlotMeta& Meta : kGrindGridOrder)
	{
		const CupSled::Core::EGrindDir9 TargetDir = Meta.Dir;
		SwapDirRow->AddSlot().FillWidth(1.0f).Padding(FMargin(1.0f))
		[
			SNew(SButton)
			.IsFocusable(false)
			.HAlign(HAlign_Center)
			.ContentPadding(FMargin(2.0f, 3.0f))
			.ButtonColorAndOpacity_Lambda([this, TargetDir]()
			{
				const auto* G = GetSelectedGrind();
				return (G && G->Dir == TargetDir) ? FSlateColor(kBtnGreen) : FSlateColor(kBtnInactive);
			})
			.OnClicked_Lambda([this, TargetDir]()
			{
				if (UCupSledSubsystem* Sub = OwnerSubsystem.Get(); IsValid(Sub))
				{
					CupSled::Core::SwapGrindTrickDir(Sub->GetMutableProfile().Tricks, SelectedGrindId, TargetDir);
					NotifyTrickOrProfileEdited();
				}
				return FReply::Handled();
			})
			[
				SNew(STextBlock).Font(SmallBold).ColorAndOpacity(FLinearColor::White).Text(FText::FromString(Meta.ShortLabel))
			]
		];
	}

	TSharedRef<SWidget> GrindPoseRow = MakePosePickerRow(1, GrindPoseCombo,
	                                                     [this](CupSled::Core::EPioneerPoseId NewPose)
	                                                     {
		                                                     if (auto* G = GetSelectedGrind())
		                                                     {
			                                                     G->Visual.Pose = NewPose;
			                                                     NotifyTrickOrProfileEdited();
		                                                     }
	                                                     });

	TSharedRef<SVerticalBox> SurfaceRows = SNew(SVerticalBox);
	for (int32 i = 0; i < 5; ++i)
	{
		const CupSled::Core::EGrindSurfaceKind SurfKind = kSurfaceOrder[i];
		const FString SurfLabel = UTF8_TO_TCHAR(CupSled::Core::GetSurfaceKindName(SurfKind));
		SurfaceRows->AddSlot().AutoHeight().Padding(FMargin(0.0f, 2.0f))
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(FMargin(2.0f, 0.0f, 6.0f, 0.0f))
			[
				SNew(SBox).WidthOverride(105.0f)
				[
					SNew(STextBlock).Font(RegularFont).ColorAndOpacity(kTextPrimary).Text(FText::FromString(SurfLabel))
				]
			]
			+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(FMargin(0.0f, 0.0f, 6.0f, 0.0f))
			[
				SAssignNew(SurfacePrefixBoxes[i], SEditableTextBox)
				.Font(RegularFont)
				.HintText(INVTEXT("Prefix (optional)"))
				.ClearKeyboardFocusOnCommit(true)
				.RevertTextOnEscape(true)
				.OnTextChanged_Lambda([this, SurfKind](const FText& NewText)
				{
					if (UCupSledSubsystem* Sub = OwnerSubsystem.Get(); IsValid(Sub))
					{
						if (auto* Mod = CupSled::Core::FindMutableGrindSurfaceModifier(Sub->GetMutableProfile().Tricks, SurfKind))
						{
							const FTCHARToUTF8 Utf8(*NewText.ToString());
							Mod->Prefix.assign(Utf8.Get(), Utf8.Length());
							NotifyTrickOrProfileEdited();
						}
					}
				})
				.OnTextCommitted_Lambda([](const FText&, ETextCommit::Type)
				{
					if (FSlateApplication::IsInitialized())
					{
						FSlateApplication::Get().SetAllUserFocusToGameViewport();
					}
				})
			]
			+ SHorizontalBox::Slot().AutoWidth()
			[
				SNew(SBox).WidthOverride(110.0f)
				[
					SNew(SSpinBox<double>)
					.Font(RegularFont)
					.MinValue(0.0).MaxValue(50000.0)
					.MinSliderValue(0.0).MaxSliderValue(5000.0)
					.Delta(10.0)
					.MinFractionalDigits(0).MaxFractionalDigits(0)
					.ClearKeyboardFocusOnCommit(true)
					.RevertTextOnEscape(true)
					.Value_Lambda([this, SurfKind]()
					{
						const UCupSledSubsystem* Sub = OwnerSubsystem.Get();
						if (IsValid(Sub))
						{
							if (const auto* Mod = CupSled::Core::FindGrindSurfaceModifier(Sub->GetActiveProfile().Tricks, SurfKind))
							{
								return static_cast<double>(Mod->BonusPoints);
							}
						}
						return 0.0;
					})
					.OnValueChanged_Lambda([this, SurfKind](double V)
					{
						if (UCupSledSubsystem* Sub = OwnerSubsystem.Get(); IsValid(Sub))
						{
							if (auto* Mod = CupSled::Core::FindMutableGrindSurfaceModifier(Sub->GetMutableProfile().Tricks, SurfKind))
							{
								Mod->BonusPoints = FMath::Clamp(static_cast<int32>(FMath::RoundToInt(V)), 0, 50000);
								NotifyTrickOrProfileEdited();
							}
						}
					})
				]
			]
		];
	}

	return SNew(SScrollBox)
		+ SScrollBox::Slot().Padding(FMargin(0.0f, 0.0f, 0.0f, 6.0f)) [ MakeLivePreviewBar(1) ]
		+ SScrollBox::Slot().Padding(FMargin(0.0f, 2.0f)) [ MakeSectionTitle(TEXT("GRIND STANCES (HOLD CTRL + MOUSE DIR — NO CLICK NEEDED)")) ]
		+ SScrollBox::Slot().Padding(FMargin(0.0f, 3.0f)) [ GrindGrid ]
		+ SScrollBox::Slot().Padding(FMargin(0.0f, 4.0f, 0.0f, 2.0f)) [ MakeSectionTitle(TEXT("SELECTED GRIND SETTINGS")) ]
		+ SScrollBox::Slot().Padding(FMargin(0.0f, 2.0f))
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(FMargin(2.0f, 0.0f, 8.0f, 0.0f))
			[
				SNew(STextBlock).Font(RegularFont).ColorAndOpacity(kTextPrimary).Text(INVTEXT("Grind Name"))
			]
			+ SHorizontalBox::Slot().FillWidth(1.0f)
			[
				SAssignNew(GrindNameBox, SEditableTextBox)
				.Font(RegularFont)
				.ClearKeyboardFocusOnCommit(true)
				.RevertTextOnEscape(true)
				.OnTextChanged_Lambda([this](const FText& NewText)
				{
					if (auto* G = GetSelectedGrind())
					{
						const FTCHARToUTF8 Utf8(*NewText.ToString());
						G->Name.assign(Utf8.Get(), Utf8.Length());
						NotifyTrickOrProfileEdited();
					}
				})
				.OnTextCommitted_Lambda([](const FText&, ETextCommit::Type)
				{
					if (FSlateApplication::IsInitialized())
					{
						FSlateApplication::Get().SetAllUserFocusToGameViewport();
					}
				})
			]
		]
		+ SScrollBox::Slot()
		[
			MakeDoubleParamRow(
				TEXT("Points / Sec"),
				TEXT("ELI5: Continuous grind score added every second while riding this stance."),
				[this]() { const auto* G = GetSelectedGrind(); return G ? static_cast<double>(G->PointsPerSec) : 0.0; },
				[this](double V) { if (auto* G = GetSelectedGrind()) { G->PointsPerSec = FMath::Clamp(static_cast<int32>(FMath::RoundToInt(V)), 0, 50000); NotifyTrickOrProfileEdited(); } },
				0.0, 50000.0, 10.0, 0)
		]
		+ SScrollBox::Slot().Padding(FMargin(0.0f, 3.0f))
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(2.0f, 0.0f, 0.0f, 2.0f))
			[
				SNew(STextBlock).Font(RegularFont).ColorAndOpacity(kTextMuted).Text(INVTEXT("Swap Grind Compass Slot (1:1):"))
			]
			+ SVerticalBox::Slot().AutoHeight() [ SwapDirRow ]
		]
		+ SScrollBox::Slot().Padding(FMargin(0.0f, 4.0f, 0.0f, 4.0f))
		[
			GrindPoseRow
		]
		+ SScrollBox::Slot().Padding(FMargin(0.0f, 2.0f))
		[
			MakeTrickVisualRows([this]() { auto* G = GetSelectedGrind(); return G ? &G->Visual : nullptr; })
		]
		+ SScrollBox::Slot().Padding(FMargin(0.0f, 8.0f, 0.0f, 2.0f))
		[
			MakeSectionTitle(TEXT("SURFACE MODIFIERS (PIPE / BEAM / RAIL PREFIX + BONUS)"))
		]
		+ SScrollBox::Slot().Padding(FMargin(0.0f, 3.0f))
		[
			SurfaceRows
		]
		+ SScrollBox::Slot().Padding(FMargin(0.0f, 8.0f, 0.0f, 2.0f))
		[
			MakeSectionTitle(TEXT("BALANCE METER (PREVIEW) & COLOR-SAFE GRIND TAGGING"))
		]
		+ SScrollBox::Slot()
		[
			MakeBoolParamRow(
				TEXT("Enable Grind Balance Meter (Preview)"),
				TEXT("ELI5: Optional Tony Hawk style balance needle while grinding. Steer A/D carefully to stay centered or bail! (Off by default)"),
				[this]() { const auto* S = OwnerSubsystem.Get(); return IsValid(S) && S->GetActiveProfile().Tuning.bEnableGrindBalanceMeter; },
				[this](bool B) { if (auto* S = OwnerSubsystem.Get(); IsValid(S)) { S->GetMutableProfile().Tuning.bEnableGrindBalanceMeter = B; S->NotifyTuningModified(); } })
		]
		+ SScrollBox::Slot()
		[
			MakeDoubleParamRow(
				TEXT("Grind Balance Drift Difficulty"),
				TEXT("ELI5: How strongly the optional grind balance meter wobbles away from center (1.0 = standard)."),
				[this]() { const auto* S = OwnerSubsystem.Get(); return IsValid(S) ? S->GetActiveProfile().Tuning.GrindBalanceDifficulty : 1.0; },
				[this](double V) { if (auto* S = OwnerSubsystem.Get(); IsValid(S)) { S->GetMutableProfile().Tuning.GrindBalanceDifficulty = V; S->NotifyTuningModified(); } },
				0.25, 2.5, 0.05, 2)
		]
		+ SScrollBox::Slot()
		[
			MakeBoolParamRow(
				TEXT("Show Grind-Tag Wireframe Outlines (On Foot)"),
				TEXT("ELI5: Draws a green/red wireframe outline on beams, rails, foundations, or barriers you aim at on foot! Press [Z] on foot to toggle grindable on/off without altering paint or custom colors (or [G] for Vert)."),
				[this]() { const auto* S = OwnerSubsystem.Get(); return IsValid(S) && S->GetActiveProfile().Tuning.bShowGrindTagOutlines; },
				[this](bool B) { if (auto* S = OwnerSubsystem.Get(); IsValid(S)) { S->GetMutableProfile().Tuning.bShowGrindTagOutlines = B; S->NotifyTuningModified(); } })
		];
}

TSharedRef<SWidget> SCupSledLiveEditor::BuildBodyFlipsTab()
{
	const FSlateFontInfo RegularFont = FCoreStyle::GetDefaultFontStyle("Regular", 10);

	TSharedRef<SVerticalBox> FlipRows = SNew(SVerticalBox);
	for (int32 i = 0; i < 7; ++i)
	{
		FlipRows->AddSlot().AutoHeight().Padding(FMargin(0.0f, 2.0f))
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(FMargin(2.0f, 0.0f, 6.0f, 0.0f))
			[
				SNew(SBox).WidthOverride(165.0f)
				[
					SNew(STextBlock).Font(RegularFont).ColorAndOpacity(kTextPrimary).Text(FText::FromString(kFlipLabels[i]))
				]
			]
			+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(FMargin(0.0f, 0.0f, 6.0f, 0.0f))
			[
				SAssignNew(FlipNameBoxes[i], SEditableTextBox)
				.Font(RegularFont)
				.ClearKeyboardFocusOnCommit(true)
				.RevertTextOnEscape(true)
				.OnTextChanged_Lambda([this, i](const FText& NewText)
				{
					if (UCupSledSubsystem* Sub = OwnerSubsystem.Get(); IsValid(Sub))
					{
						if (std::string* NamePtr = GetFlipNamePtr(Sub->GetMutableProfile().Tricks.FlipConfig, i))
						{
							const FTCHARToUTF8 Utf8(*NewText.ToString());
							NamePtr->assign(Utf8.Get(), Utf8.Length());
							NotifyTrickOrProfileEdited();
						}
					}
				})
				.OnTextCommitted_Lambda([](const FText&, ETextCommit::Type)
				{
					if (FSlateApplication::IsInitialized())
					{
						FSlateApplication::Get().SetAllUserFocusToGameViewport();
					}
				})
			]
			+ SHorizontalBox::Slot().AutoWidth()
			[
				SNew(SBox).WidthOverride(105.0f)
				[
					SNew(SSpinBox<double>)
					.Font(RegularFont)
					.MinValue(0.0).MaxValue(100000.0)
					.MinSliderValue(0.0).MaxSliderValue(5000.0)
					.Delta(25.0)
					.MinFractionalDigits(0).MaxFractionalDigits(0)
					.ClearKeyboardFocusOnCommit(true)
					.RevertTextOnEscape(true)
					.Value_Lambda([this, i]()
					{
						if (UCupSledSubsystem* Sub = OwnerSubsystem.Get(); IsValid(Sub))
						{
							if (const int32* Ptr = GetFlipPointsPtr(Sub->GetMutableProfile().Tricks.FlipConfig, i))
							{
								return static_cast<double>(*Ptr);
							}
						}
						return 0.0;
					})
					.OnValueChanged_Lambda([this, i](double V)
					{
						if (UCupSledSubsystem* Sub = OwnerSubsystem.Get(); IsValid(Sub))
						{
							if (int32* Ptr = GetFlipPointsPtr(Sub->GetMutableProfile().Tricks.FlipConfig, i))
							{
								*Ptr = FMath::Clamp(static_cast<int32>(FMath::RoundToInt(V)), 0, 100000);
								NotifyTrickOrProfileEdited();
							}
						}
					})
				]
			]
		];
	}

	return SNew(SScrollBox) +
	       SScrollBox::Slot().Padding(
	           FMargin(0.0f, 2.0f))[MakeSectionTitle(TEXT("BODY FLIPS & SPINS (SPACE / R) — NAMES & SCORES"))] +
	       SScrollBox::Slot().Padding(FMargin(0.0f, 3.0f))[FlipRows];
}

TSharedRef<SWidget> SCupSledLiveEditor::BuildHudAudioTab()
{
	const FSlateFontInfo SmallBold = FCoreStyle::GetDefaultFontStyle("Bold", 9);
	const FSlateFontInfo RegularFont = FCoreStyle::GetDefaultFontStyle("Regular", 10);
	const FSlateFontInfo HintFont = FCoreStyle::GetDefaultFontStyle("Regular", 9);

	auto HudGet = [this](auto MemPtr) -> bool
	{
		const UCupSledSubsystem* Sub = OwnerSubsystem.Get();
		return IsValid(Sub) && (Sub->GetActiveProfile().HudStyle.*MemPtr);
	};
	auto HudSet = [this](auto MemPtr, bool B)
	{
		if (UCupSledSubsystem* Sub = OwnerSubsystem.Get(); IsValid(Sub))
		{
			Sub->GetMutableProfile().HudStyle.*MemPtr = B;
			Sub->NotifyHudStyleModified();
		}
	};

	auto ToggleBtn = [SmallBold](const FString& OnLabel, const FString& OffLabel, const FString& Tooltip,
	                             TFunction<bool()> IsOn, TFunction<void()> OnClick) -> TSharedRef<SWidget>
	{
		return SNew(SButton)
			.IsFocusable(false)
			.HAlign(HAlign_Center)
			.ToolTipText(FText::FromString(Tooltip))
			.ContentPadding(FMargin(6.0f, 5.0f))
			.ButtonColorAndOpacity_Lambda([IsOn]() { return IsOn() ? FSlateColor(kBtnGreen) : FSlateColor(kBtnInactive); })
			.OnClicked_Lambda([OnClick]() { OnClick(); return FReply::Handled(); })
			[
				SNew(STextBlock)
				.Font(SmallBold)
				.ColorAndOpacity(FLinearColor::White)
				.Text_Lambda([IsOn, OnLabel, OffLabel]() { return FText::FromString(IsOn() ? OnLabel : OffLabel); })
			];
	};

	// 3x3 Screen Anchor Grid
	struct FAnchorMeta
	{
		CupSled::Core::EHudAnchorPreset Anchor;
		const TCHAR* Label;
	};
	const FAnchorMeta kAnchorGrid[9] = {{CupSled::Core::EHudAnchorPreset::TopLeft, TEXT("Top Left")},
	                                    {CupSled::Core::EHudAnchorPreset::TopCenter, TEXT("Top Ctr")},
	                                    {CupSled::Core::EHudAnchorPreset::TopRight, TEXT("Top Right")},
	                                    {CupSled::Core::EHudAnchorPreset::CenterLeft, TEXT("Mid Left")},
	                                    {CupSled::Core::EHudAnchorPreset::Center, TEXT("Center")},
	                                    {CupSled::Core::EHudAnchorPreset::CenterRight, TEXT("Mid Right")},
	                                    {CupSled::Core::EHudAnchorPreset::BottomLeft, TEXT("Bot Left")},
	                                    {CupSled::Core::EHudAnchorPreset::BottomCenter, TEXT("Bot Ctr")},
	                                    {CupSled::Core::EHudAnchorPreset::BottomRight, TEXT("Bot Right")}};

	TSharedRef<SVerticalBox> AnchorGridBox = SNew(SVerticalBox);
	for (int32 R = 0; R < 3; ++R)
	{
		TSharedRef<SHorizontalBox> Row = SNew(SHorizontalBox);
		for (int32 C = 0; C < 3; ++C)
		{
			const auto Anchor = kAnchorGrid[R * 3 + C].Anchor;
			const TCHAR* Label = kAnchorGrid[R * 3 + C].Label;
			Row->AddSlot().FillWidth(1.0f).Padding(FMargin(2.0f))
			[
				SNew(SButton)
				.IsFocusable(false)
				.HAlign(HAlign_Center)
				.ContentPadding(FMargin(4.0f, 4.0f))
				.ButtonColorAndOpacity_Lambda([this, Anchor]()
				{
					const UCupSledSubsystem* Sub = OwnerSubsystem.Get();
					return (IsValid(Sub) && Sub->GetActiveProfile().HudStyle.Anchor == Anchor)
						? FSlateColor(kBtnGreen)
						: FSlateColor(kBtnInactive);
				})
				.OnClicked_Lambda([this, Anchor, Label]()
				{
					if (UCupSledSubsystem* Sub = OwnerSubsystem.Get(); IsValid(Sub))
					{
						Sub->GetMutableProfile().HudStyle.Anchor = Anchor;
						Sub->NotifyHudStyleModified();
						SetStatusMessage(FString::Printf(TEXT("Anchored Tricks HUD to %s."), Label));
					}
					return FReply::Handled();
				})
				[
					SNew(STextBlock).Font(SmallBold).ColorAndOpacity(FLinearColor::White).Text(FText::FromString(Label))
				]
			];
		}
		AnchorGridBox->AddSlot().AutoHeight()[Row];
	}

	// Theme Preset Row
	struct FThemeMeta
	{
		CupSled::Core::EHudThemePreset Preset;
		const TCHAR* Label;
	};
	const FThemeMeta kThemes[4] = {{CupSled::Core::EHudThemePreset::ClassicMinimal, TEXT("Classic")},
	                               {CupSled::Core::EHudThemePreset::ArcadeCard, TEXT("Arcade Card")},
	                               {CupSled::Core::EHudThemePreset::NeonSSX, TEXT("Neon SSX")},
	                               {CupSled::Core::EHudThemePreset::FicsitIndustrial, TEXT("FICSIT")}};

	TSharedRef<SHorizontalBox> ThemeRow = SNew(SHorizontalBox);
	for (const FThemeMeta& TM : kThemes)
	{
		const auto Preset = TM.Preset;
		const TCHAR* Label = TM.Label;
		ThemeRow->AddSlot().FillWidth(1.0f).Padding(FMargin(0.0f, 0.0f, 3.0f, 0.0f))
		[
			SNew(SButton)
			.IsFocusable(false)
			.HAlign(HAlign_Center)
			.ContentPadding(FMargin(4.0f, 5.0f))
			.ButtonColorAndOpacity_Lambda([this, Preset]()
			{
				const UCupSledSubsystem* Sub = OwnerSubsystem.Get();
				return (IsValid(Sub) && Sub->GetActiveProfile().HudStyle.Theme == Preset)
					? FSlateColor(kBtnGreen)
					: FSlateColor(kBtnInactive);
			})
			.OnClicked_Lambda([this, Preset, Label]()
			{
				if (UCupSledSubsystem* Sub = OwnerSubsystem.Get(); IsValid(Sub))
				{
					CupSled::Core::ApplyHudThemePreset(Sub->GetMutableProfile().HudStyle, Preset);
					Sub->NotifyHudStyleModified();
					SetStatusMessage(FString::Printf(TEXT("Applied '%s' Tricks HUD theme."), Label));
				}
				return FReply::Handled();
			})
			[
				SNew(STextBlock).Font(SmallBold).ColorAndOpacity(FLinearColor::White).Text(FText::FromString(Label))
			]
		];
	}
	ThemeRow->AddSlot().AutoWidth()
	[
		SNew(SButton)
		.IsFocusable(false)
		.HAlign(HAlign_Center)
		.ButtonColorAndOpacity(kBtnRed)
		.ContentPadding(FMargin(7.0f, 5.0f))
		.OnClicked_Lambda([this]()
		{
			if (UCupSledSubsystem* Sub = OwnerSubsystem.Get(); IsValid(Sub))
			{
				Sub->ResetHudStyleToDefaults();
				SetStatusMessage(TEXT("Reset Tricks HUD position, colors & vanilla hide toggles to defaults."));
			}
			return FReply::Handled();
		})
		[
			SNew(STextBlock).Font(SmallBold).ColorAndOpacity(FLinearColor::White).Text(INVTEXT("Reset HUD"))
		]
	];

	// Score Color Quick Swatches
	struct FSwatchMeta
	{
		const TCHAR* Name;
		double R, G, B;
	};
	const FSwatchMeta kSwatches[6] = {{TEXT("White"), 1.0, 1.0, 1.0},   {TEXT("Amber"), 0.98, 0.62, 0.12},
	                                  {TEXT("Cyan"), 0.18, 0.95, 1.0},  {TEXT("Pink"), 1.0, 0.36, 0.82},
	                                  {TEXT("Lime"), 0.42, 0.98, 0.46}, {TEXT("Gold"), 1.0, 0.84, 0.20}};

	TSharedRef<SHorizontalBox> SwatchRow = SNew(SHorizontalBox);
	for (int32 i = 0; i < 6; ++i)
	{
		const FSwatchMeta Sw = kSwatches[i];
		SwatchRow->AddSlot().FillWidth(1.0f).Padding(FMargin(i == 0 ? 0.0f : 3.0f, 0.0f, 0.0f, 0.0f))
		[
			SNew(SButton)
			.IsFocusable(false)
			.HAlign(HAlign_Center)
			.ButtonColorAndOpacity(CupSled::UI::Srgb01ToLinear(Sw.R, Sw.G, Sw.B, 1.0f))
			.ContentPadding(FMargin(3.0f, 4.0f))
			.OnClicked_Lambda([this, Sw]()
			{
				if (UCupSledSubsystem* Sub = OwnerSubsystem.Get(); IsValid(Sub))
				{
					auto& H = Sub->GetMutableProfile().HudStyle;
					H.ScoreColorRgb = {Sw.R, Sw.G, Sw.B};
					H.Theme = CupSled::Core::EHudThemePreset::Custom;
					Sub->NotifyHudStyleModified();
				}
				return FReply::Handled();
			})
			[
				SNew(STextBlock)
				.Font(SmallBold)
				.ColorAndOpacity(FLinearColor::Black)
				.Text(FText::FromString(Sw.Name))
			]
		];
	}

	// Compact RGB 3-axis row helper
	auto MakeRgbRow =
	    [this, RegularFont](
	        const FString& Label, const FString& Tooltip,
	        TFunction<CupSled::Core::DVec3*(CupSled::Core::FSledHudStyleConfig&)> GetRgbPtr) -> TSharedRef<SWidget>
	{
		TSharedRef<SHorizontalBox> Row = SNew(SHorizontalBox).ToolTipText(FText::FromString(Tooltip));
		Row->AddSlot()
		    .FillWidth(1.0f)
		    .VAlign(VAlign_Center)
		    .Padding(FMargin(2.0f, 0.0f, 6.0f, 0.0f))[SNew(STextBlock)
		                                                  .Font(RegularFont)
		                                                  .ColorAndOpacity(kTextPrimary)
		                                                  .ToolTipText(FText::FromString(Tooltip))
		                                                  .Text(FText::FromString(Label))];
		for (int32 Ch = 0; Ch < 3; ++Ch)
		{
			Row->AddSlot().AutoWidth().Padding(FMargin(3.0f, 1.0f, 0.0f, 1.0f))
			[
				SNew(SBox).WidthOverride(82.0f)
				[
					SNew(SSpinBox<double>)
					.Font(RegularFont)
					.MinValue(0.0).MaxValue(1.0)
					.MinSliderValue(0.0).MaxSliderValue(1.0)
					.Delta(0.02)
					.MinFractionalDigits(2).MaxFractionalDigits(2)
					.ClearKeyboardFocusOnCommit(true)
					.RevertTextOnEscape(true)
					.Value_Lambda([this, GetRgbPtr, Ch]()
					{
						if (UCupSledSubsystem* Sub = OwnerSubsystem.Get(); IsValid(Sub))
						{
							if (const auto* V = GetRgbPtr(Sub->GetMutableProfile().HudStyle))
							{
								return (Ch == 0) ? V->X : ((Ch == 1) ? V->Y : V->Z);
							}
						}
						return 1.0;
					})
					.OnValueChanged_Lambda([this, GetRgbPtr, Ch](double Val)
					{
						if (UCupSledSubsystem* Sub = OwnerSubsystem.Get(); IsValid(Sub))
						{
							if (auto* V = GetRgbPtr(Sub->GetMutableProfile().HudStyle))
							{
								if (Ch == 0) V->X = Val;
								else if (Ch == 1) V->Y = Val;
								else V->Z = Val;
								Sub->GetMutableProfile().HudStyle.Theme = CupSled::Core::EHudThemePreset::Custom;
								Sub->NotifyHudStyleModified();
							}
						}
					})
				]
			];
		}
		return Row;
	};

	return SNew(SScrollBox)
		+ SScrollBox::Slot().Padding(FMargin(0.0f, 2.0f)) [ MakeSectionTitle(TEXT("SOUND EFFECTS & VOLUME (LANDING VARIETY + WIPEOUTS)")) ]
		+ SScrollBox::Slot()
		[
			MakeDoubleParamRow(
				TEXT("SFX Volume (%)"),
				TEXT("ELI5: Loudness of sled landing, grind, and fuse-blown wipeout sound effects (0% = silent, 100% = full)."),
				[this]() { const auto* S = OwnerSubsystem.Get(); return IsValid(S) ? (S->GetActiveConfig().SfxVolume * 100.0) : 75.0; },
				[this](double V) { if (auto* S = OwnerSubsystem.Get(); IsValid(S)) { S->GetMutableProfile().Tuning.SfxVolume = FMath::Clamp(V / 100.0, 0.0, 1.0); S->NotifyAudioSettingsModified(); } },
				0.0, 100.0, 5.0, 0)
		]
		+ SScrollBox::Slot().Padding(FMargin(0.0f, 3.0f))
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(FMargin(0.0f, 0.0f, 4.0f, 0.0f))
			[
				SNew(SButton)
				.IsFocusable(false)
				.HAlign(HAlign_Center)
				.ButtonColorAndOpacity(kBtnActive)
				.ContentPadding(FMargin(6.0f, 4.0f))
				.OnClicked_Lambda([this]()
				{
					if (UCupSledSubsystem* Sub = OwnerSubsystem.Get(); IsValid(Sub))
					{
						Sub->PlayTestLandingSfx();
						SetStatusMessage(TEXT("Played sample landing variety sound at current volume."));
					}
					return FReply::Handled();
				})
				[
					SNew(STextBlock).Font(SmallBold).ColorAndOpacity(FLinearColor::White).Text(INVTEXT("Test Landing SFX"))
				]
			]
			+ SHorizontalBox::Slot().FillWidth(1.0f)
			[
				SNew(SButton)
				.IsFocusable(false)
				.HAlign(HAlign_Center)
				.ButtonColorAndOpacity(kBtnRed)
				.ContentPadding(FMargin(6.0f, 4.0f))
				.OnClicked_Lambda([this]()
				{
					if (UCupSledSubsystem* Sub = OwnerSubsystem.Get(); IsValid(Sub))
					{
						Sub->PlayTestWipeoutSfx();
						SetStatusMessage(TEXT("Played fuse-blown wipeout SFX at current volume."));
					}
					return FReply::Handled();
				})
				[
					SNew(STextBlock).Font(SmallBold).ColorAndOpacity(FLinearColor::White).Text(INVTEXT("Test Wipeout SFX"))
				]
			]
		]
		+ SScrollBox::Slot()
		[
			MakeBoolParamRow(
				TEXT("Enable Sound Effects (Master)"),
				TEXT("ELI5: Master switch for all sled sound effects."),
				[this]() { const auto* S = OwnerSubsystem.Get(); return IsValid(S) && S->GetActiveConfig().bEnableTrickAudio; },
				[this](bool B) { if (auto* S = OwnerSubsystem.Get(); IsValid(S)) { S->GetMutableProfile().Tuning.bEnableTrickAudio = B; S->NotifyAudioSettingsModified(); } })
		]
		+ SScrollBox::Slot()
		[
			MakeBoolParamRow(
				TEXT("Landing Variety Sounds (Clean Landings Only)"),
				TEXT("ELI5: Plays a varied celebratory sound only when you stick a trick landing — flips and grabs stay silent in mid-air."),
				[this]() { const auto* S = OwnerSubsystem.Get(); return IsValid(S) && S->GetActiveConfig().bEnableLandingSfx; },
				[this](bool B) { if (auto* S = OwnerSubsystem.Get(); IsValid(S)) { S->GetMutableProfile().Tuning.bEnableLandingSfx = B; S->NotifyAudioSettingsModified(); } })
		]
		+ SScrollBox::Slot()
		[
			MakeBoolParamRow(
				TEXT("Wipeout Fuse-Blown Sound"),
				TEXT("ELI5: Plays Satisfactory's blown-fuse sound when you crash or miss a catch."),
				[this]() { const auto* S = OwnerSubsystem.Get(); return IsValid(S) && S->GetActiveConfig().bEnableWipeoutSfx; },
				[this](bool B) { if (auto* S = OwnerSubsystem.Get(); IsValid(S)) { S->GetMutableProfile().Tuning.bEnableWipeoutSfx = B; S->NotifyAudioSettingsModified(); } })
		]
		+ SScrollBox::Slot()
		[
			MakeBoolParamRow(
				TEXT("Rail Grind Sound"),
				TEXT("ELI5: Plays rail-grinding sound while riding pipes, beams, rails, tubes, or belts."),
				[this]() { const auto* S = OwnerSubsystem.Get(); return IsValid(S) && S->GetActiveConfig().bEnableGrindSfx; },
				[this](bool B) { if (auto* S = OwnerSubsystem.Get(); IsValid(S)) { S->GetMutableProfile().Tuning.bEnableGrindSfx = B; S->NotifyAudioSettingsModified(); } })
		]

		+ SScrollBox::Slot().Padding(FMargin(0.0f, 8.0f, 0.0f, 2.0f)) [ MakeSectionTitle(TEXT("HIDE VANILLA SATISFACTORY UI WHILE SLEDDING")) ]
		+ SScrollBox::Slot().Padding(FMargin(2.0f, 2.0f))
		[
			SNew(STextBlock)
			.Font(HintFont)
			.AutoWrapText(true)
			.ColorAndOpacity(kTextMuted)
			.Text(INVTEXT("Automatically hides selected vanilla HUD clutter while riding a Factory Cart, and restores it cleanly on exit or pause."))
		]
		+ SScrollBox::Slot().Padding(FMargin(0.0f, 2.0f, 0.0f, 4.0f))
		[
			ToggleBtn(
				TEXT("Previewing Vanilla UI Hide NOW (Click to Stop)"),
				TEXT("Preview Vanilla UI Hiding Right Now"),
				TEXT("ELI5: Temporarily previews your vanilla HUD hide checkboxes even while parked."),
				[this]() { const auto* S = OwnerSubsystem.Get(); return IsValid(S) && S->IsPreviewVanillaHideInEditor(); },
				[this]() { if (auto* S = OwnerSubsystem.Get(); IsValid(S)) S->SetPreviewVanillaHideInEditor(!S->IsPreviewVanillaHideInEditor()); })
		]
		+ SScrollBox::Slot() [ MakeBoolParamRow(TEXT("Hide Vanilla Tooltips & Keybind Hints"), TEXT("ELI5: Hides bottom/vehicle keybind tooltip bars while sledding so they never block your Tricks HUD."), [HudGet]() { return HudGet(&CupSled::Core::FSledHudStyleConfig::bHideVanillaTooltips); }, [HudSet](bool B) { HudSet(&CupSled::Core::FSledHudStyleConfig::bHideVanillaTooltips, B); }) ]
		+ SScrollBox::Slot() [ MakeBoolParamRow(TEXT("Hide Vanilla Vehicle HUD / Speedometer"), TEXT("ELI5: Hides the stock cart HUD overlay."), [HudGet]() { return HudGet(&CupSled::Core::FSledHudStyleConfig::bHideVanillaVehicleHud); }, [HudSet](bool B) { HudSet(&CupSled::Core::FSledHudStyleConfig::bHideVanillaVehicleHud, B); }) ]
		+ SScrollBox::Slot() [ MakeBoolParamRow(TEXT("Hide Vanilla Compass"), TEXT("ELI5: Hides the top navigation compass while riding."), [HudGet]() { return HudGet(&CupSled::Core::FSledHudStyleConfig::bHideVanillaCompass); }, [HudSet](bool B) { HudSet(&CupSled::Core::FSledHudStyleConfig::bHideVanillaCompass, B); }) ]
		+ SScrollBox::Slot() [ MakeBoolParamRow(TEXT("Hide Vanilla Crosshair"), TEXT("ELI5: Hides the center reticle crosshair while sledding."), [HudGet]() { return HudGet(&CupSled::Core::FSledHudStyleConfig::bHideVanillaCrosshair); }, [HudSet](bool B) { HudSet(&CupSled::Core::FSledHudStyleConfig::bHideVanillaCrosshair, B); }) ]
		+ SScrollBox::Slot() [ MakeBoolParamRow(TEXT("Hide Equipment & To-Do Side HUD"), TEXT("ELI5: Hides hand/body equipment boxes, tutorials, and the to-do list while sledding."), [HudGet]() { return HudGet(&CupSled::Core::FSledHudStyleConfig::bHideVanillaSideHud); }, [HudSet](bool B) { HudSet(&CupSled::Core::FSledHudStyleConfig::bHideVanillaSideHud, B); }) ]
		+ SScrollBox::Slot() [ MakeBoolParamRow(TEXT("Hide ALL Vanilla HUD While Sledding"), TEXT("ELI5: Uses clean cinematic HUD mode while driving a sled (pause & build menus still work normally)."), [HudGet]() { return HudGet(&CupSled::Core::FSledHudStyleConfig::bHideAllVanillaHud); }, [HudSet](bool B) { HudSet(&CupSled::Core::FSledHudStyleConfig::bHideAllVanillaHud, B); }) ]

		+ SScrollBox::Slot().Padding(FMargin(0.0f, 8.0f, 0.0f, 2.0f)) [ MakeSectionTitle(TEXT("TRICKS HUD POSITION & DRAG-TO-MOVE")) ]
		+ SScrollBox::Slot().Padding(FMargin(0.0f, 3.0f))
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(FMargin(0.0f, 0.0f, 4.0f, 0.0f))
			[
				ToggleBtn(
					TEXT("Sample HUD Preview: ON"),
					TEXT("Preview Sample Tricks HUD"),
					TEXT("ELI5: Shows a realistic sample trick combo on screen so you can style your HUD while parked."),
					[this]() { const auto* S = OwnerSubsystem.Get(); return IsValid(S) && S->IsHudPreviewSample(); },
					[this]() { if (auto* S = OwnerSubsystem.Get(); IsValid(S)) S->SetHudPreviewSample(!S->IsHudPreviewSample()); })
			]
			+ SHorizontalBox::Slot().FillWidth(1.0f)
			[
				ToggleBtn(
					TEXT("Drag Mode ON (Grab HUD!)"),
					TEXT("Drag Tricks HUD On Screen"),
					TEXT("ELI5: Highlights the Tricks HUD so you can click & drag it anywhere on your monitor!"),
					[this]() { const auto* S = OwnerSubsystem.Get(); return IsValid(S) && S->IsHudDragEditMode(); },
					[this]()
					{
						if (auto* S = OwnerSubsystem.Get(); IsValid(S))
						{
							const bool bNext = !S->IsHudDragEditMode();
							S->SetHudDragEditMode(bNext);
							if (bNext && !S->IsHudPreviewSample())
							{
								S->SetHudPreviewSample(true);
							}
						}
					})
			]
		]
		+ SScrollBox::Slot().Padding(FMargin(0.0f, 2.0f)) [ AnchorGridBox ]
		+ SScrollBox::Slot() [ MakeDoubleParamRow(TEXT("Horizontal Offset (X px)"), TEXT("ELI5: Nudges the Tricks HUD left (-) or right (+) from its chosen screen anchor."), [this]() { const auto* S = OwnerSubsystem.Get(); return IsValid(S) ? S->GetActiveProfile().HudStyle.OffsetX : 0.0; }, [this](double V) { if (auto* S = OwnerSubsystem.Get(); IsValid(S)) { S->GetMutableProfile().HudStyle.OffsetX = V; S->NotifyHudStyleModified(); } }, -960.0, 960.0, 4.0, 0) ]
		+ SScrollBox::Slot() [ MakeDoubleParamRow(TEXT("Vertical Offset (Y px)"), TEXT("ELI5: Nudges the Tricks HUD up (-) or down (+) from its chosen screen anchor."), [this]() { const auto* S = OwnerSubsystem.Get(); return IsValid(S) ? S->GetActiveProfile().HudStyle.OffsetY : -96.0; }, [this](double V) { if (auto* S = OwnerSubsystem.Get(); IsValid(S)) { S->GetMutableProfile().HudStyle.OffsetY = V; S->NotifyHudStyleModified(); } }, -540.0, 540.0, 4.0, 0) ]
		+ SScrollBox::Slot() [ MakeDoubleParamRow(TEXT("HUD Scale (x)"), TEXT("ELI5: Makes the entire Tricks HUD larger or smaller without blurry scaling."), [this]() { const auto* S = OwnerSubsystem.Get(); return IsValid(S) ? S->GetActiveProfile().HudStyle.Scale : 1.0; }, [this](double V) { if (auto* S = OwnerSubsystem.Get(); IsValid(S)) { S->GetMutableProfile().HudStyle.Scale = V; S->NotifyHudStyleModified(); } }, 0.5, 2.5, 0.05, 2) ]

		+ SScrollBox::Slot().Padding(FMargin(0.0f, 8.0f, 0.0f, 2.0f)) [ MakeSectionTitle(TEXT("TRICKS HUD APPEARANCE, THEMES & ELEMENTS")) ]
		+ SScrollBox::Slot().Padding(FMargin(0.0f, 3.0f)) [ ThemeRow ]
		+ SScrollBox::Slot().Padding(FMargin(0.0f, 3.0f)) [ SwatchRow ]
		+ SScrollBox::Slot() [ MakeDoubleParamRow(TEXT("Overall Opacity"), TEXT("ELI5: Transparency of the entire Tricks HUD (1.0 = solid)."), [this]() { const auto* S = OwnerSubsystem.Get(); return IsValid(S) ? S->GetActiveProfile().HudStyle.Opacity : 1.0; }, [this](double V) { if (auto* S = OwnerSubsystem.Get(); IsValid(S)) { S->GetMutableProfile().HudStyle.Opacity = V; S->NotifyHudStyleModified(); } }, 0.15, 1.0, 0.05, 2) ]
		+ SScrollBox::Slot() [ MakeDoubleParamRow(TEXT("Card Background Opacity"), TEXT("ELI5: Adds a dark backdrop card behind the trick text (0.0 = text only, 0.8 = frosted box)."), [this]() { const auto* S = OwnerSubsystem.Get(); return IsValid(S) ? S->GetActiveProfile().HudStyle.BackgroundAlpha : 0.0; }, [this](double V) { if (auto* S = OwnerSubsystem.Get(); IsValid(S)) { S->GetMutableProfile().HudStyle.BackgroundAlpha = V; S->GetMutableProfile().HudStyle.Theme = CupSled::Core::EHudThemePreset::Custom; S->NotifyHudStyleModified(); } }, 0.0, 0.95, 0.05, 2) ]
		+ SScrollBox::Slot() [ MakeDoubleParamRow(TEXT("Score Font Size (pt)"), TEXT("ELI5: Font size of the main combo / banked points readout."), [this]() { const auto* S = OwnerSubsystem.Get(); return IsValid(S) ? static_cast<double>(S->GetActiveProfile().HudStyle.ScoreFontSize) : 28.0; }, [this](double V) { if (auto* S = OwnerSubsystem.Get(); IsValid(S)) { S->GetMutableProfile().HudStyle.ScoreFontSize = FMath::RoundToInt(V); S->NotifyHudStyleModified(); } }, 14.0, 56.0, 1.0, 0) ]
		+ SScrollBox::Slot() [ MakeDoubleParamRow(TEXT("Chain Font Size (pt)"), TEXT("ELI5: Font size of the trick list text beneath the score."), [this]() { const auto* S = OwnerSubsystem.Get(); return IsValid(S) ? static_cast<double>(S->GetActiveProfile().HudStyle.ChainFontSize) : 18.0; }, [this](double V) { if (auto* S = OwnerSubsystem.Get(); IsValid(S)) { S->GetMutableProfile().HudStyle.ChainFontSize = FMath::RoundToInt(V); S->NotifyHudStyleModified(); } }, 10.0, 36.0, 1.0, 0) ]
		+ SScrollBox::Slot() [ MakeDoubleParamRow(TEXT("Text Outline Thickness (px)"), TEXT("ELI5: Black outline around letters for readability over bright snow/sky."), [this]() { const auto* S = OwnerSubsystem.Get(); return IsValid(S) ? static_cast<double>(S->GetActiveProfile().HudStyle.OutlineThickness) : 2.0; }, [this](double V) { if (auto* S = OwnerSubsystem.Get(); IsValid(S)) { S->GetMutableProfile().HudStyle.OutlineThickness = FMath::RoundToInt(V); S->NotifyHudStyleModified(); } }, 0.0, 6.0, 1.0, 0) ]
		+ SScrollBox::Slot() [ MakeRgbRow(TEXT("Score Color (R / G / B)"), TEXT("ELI5: RGB color (0..1) of the main score readout."), [](auto& H) { return &H.ScoreColorRgb; }) ]
		+ SScrollBox::Slot() [ MakeRgbRow(TEXT("Chain Color (R / G / B)"), TEXT("ELI5: RGB color (0..1) of the trick chain text beneath the score."), [](auto& H) { return &H.ChainColorRgb; }) ]
		+ SScrollBox::Slot() [ MakeRgbRow(TEXT("Accent & Bar Color (R / G / B)"), TEXT("ELI5: RGB color (0..1) of the grace bar, landmark banner, and speedometer."), [](auto& H) { return &H.AccentColorRgb; }) ]
		+ SScrollBox::Slot() [ MakeRgbRow(TEXT("Wipeout Color (R / G / B)"), TEXT("ELI5: RGB color (0..1) of the WIPEOUT banner when you crash."), [](auto& H) { return &H.WipeoutColorRgb; }) ]
		+ SScrollBox::Slot() [ MakeRgbRow(TEXT("Card Background (R / G / B)"), TEXT("ELI5: RGB color (0..1) of the optional card backdrop."), [](auto& H) { return &H.BackgroundColorRgb; }) ]
		+ SScrollBox::Slot() [ MakeBoolParamRow(TEXT("Show Tricks HUD"), TEXT("ELI5: Master visibility toggle for the entire Tricks HUD."), [HudGet]() { return HudGet(&CupSled::Core::FSledHudStyleConfig::bShowTrickHud); }, [HudSet](bool B) { HudSet(&CupSled::Core::FSledHudStyleConfig::bShowTrickHud, B); }) ]
		+ SScrollBox::Slot() [ MakeBoolParamRow(TEXT("Show Trick Chain Line"), TEXT("ELI5: Displays the list of chained trick names under the multiplier."), [HudGet]() { return HudGet(&CupSled::Core::FSledHudStyleConfig::bShowTrickChain); }, [HudSet](bool B) { HudSet(&CupSled::Core::FSledHudStyleConfig::bShowTrickChain, B); }) ]
		+ SScrollBox::Slot() [ MakeBoolParamRow(TEXT("Show Combo Grace Bar"), TEXT("ELI5: Displays the countdown bar showing how much time remains to keep your combo alive."), [HudGet]() { return HudGet(&CupSled::Core::FSledHudStyleConfig::bShowGraceBar); }, [HudSet](bool B) { HudSet(&CupSled::Core::FSledHudStyleConfig::bShowGraceBar, B); }) ]
		+ SScrollBox::Slot() [ MakeBoolParamRow(TEXT("Show Tricksit Landmark Banner"), TEXT("ELI5: Shows spot/gap bonus banners when hitting placed Tricksit Cams."), [HudGet]() { return HudGet(&CupSled::Core::FSledHudStyleConfig::bShowLandmarkBanner); }, [HudSet](bool B) { HudSet(&CupSled::Core::FSledHudStyleConfig::bShowLandmarkBanner, B); }) ]
		+ SScrollBox::Slot() [ MakeBoolParamRow(TEXT("Show Idle Session Score"), TEXT("ELI5: Keeps your total session SCORE visible even between combos."), [HudGet]() { return HudGet(&CupSled::Core::FSledHudStyleConfig::bShowSessionScoreWhenIdle); }, [HudSet](bool B) { HudSet(&CupSled::Core::FSledHudStyleConfig::bShowSessionScoreWhenIdle, B); }) ]
		+ SScrollBox::Slot() [ MakeBoolParamRow(TEXT("Show Sled Speedometer (km/h)"), TEXT("ELI5: Displays your live sled speed inside the Tricks HUD (handy if you hide the vanilla vehicle HUD!)."), [HudGet]() { return HudGet(&CupSled::Core::FSledHudStyleConfig::bShowSpeedometer); }, [HudSet](bool B) { HudSet(&CupSled::Core::FSledHudStyleConfig::bShowSpeedometer, B); }) ]
		+ SScrollBox::Slot() [ MakeBoolParamRow(TEXT("Show SWITCH Bonus Badge"), TEXT("ELI5: Displays a cyan SWITCH (+XX%) indicator in your Tricks HUD whenever you ride or land backward (Switch)."), [HudGet]() { return HudGet(&CupSled::Core::FSledHudStyleConfig::bShowSwitchIndicator); }, [HudSet](bool B) { HudSet(&CupSled::Core::FSledHudStyleConfig::bShowSwitchIndicator, B); }) ]
		+ SScrollBox::Slot() [ MakeBoolParamRow(TEXT("Show Dynamic Controls / Hints Overlay"), TEXT("ELI5: Shows auto-updating bottom-left sled controls that reflect live keybinds (toggle anytime with F6)."), [HudGet]() { return HudGet(&CupSled::Core::FSledHudStyleConfig::bShowControlsOverlay); }, [HudSet](bool B) { HudSet(&CupSled::Core::FSledHudStyleConfig::bShowControlsOverlay, B); }) ]
		+ SScrollBox::Slot()
		[
			SNew(SBox)
			.Visibility_Lambda([this]() { return IsDevUnlocked() ? EVisibility::Visible : EVisibility::Collapsed; })
			[
				MakeBoolParamRow(TEXT("Reveal Hidden Easter Eggs (Course Builder)"), TEXT("ELI5: Temporarily reveals all Hidden Tricksit landmarks in the world so you can find or edit secret spots."), [this]() { const auto* S = OwnerSubsystem.Get(); return IsValid(S) && S->IsRevealHiddenSpotsEnabled(); }, [this](bool B) { if (auto* S = OwnerSubsystem.Get(); IsValid(S)) S->SetRevealHiddenSpotsEnabled(B); })
			]
		];
}

TSharedRef<SWidget> SCupSledLiveEditor::BuildKeybindsTab()
{
	const FSlateFontInfo RegularFont = FCoreStyle::GetDefaultFontStyle("Regular", 10);
	const FSlateFontInfo BtnFont = FCoreStyle::GetDefaultFontStyle("Bold", 10);

	TSharedRef<SVerticalBox> BindRows = SNew(SVerticalBox);
	for (uint8 SlotIdx = 1; SlotIdx <= 19; ++SlotIdx)
	{
		const FKeybindSlotInfo& Info = kKeybindSlots[SlotIdx - 1];
		const bool bDevOnlySlot = (SlotIdx >= 18);
		BindRows->AddSlot().AutoHeight().Padding(FMargin(0.0f, 2.0f))
		[
			SNew(SHorizontalBox)
			.Visibility_Lambda([this, bDevOnlySlot]() { return (!bDevOnlySlot || IsDevUnlocked()) ? EVisibility::Visible : EVisibility::Collapsed; })
			.ToolTipText(FText::FromString(Info.Tooltip))
			+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center).Padding(FMargin(2.0f, 0.0f, 8.0f, 0.0f))
			[
				SNew(STextBlock)
				.Font(RegularFont)
				.ColorAndOpacity(kTextPrimary)
				.ToolTipText(FText::FromString(Info.Tooltip))
				.Text_Lambda([this, SlotIdx, Info]()
				{
					if (SlotIdx == 14)
					{
						return IsDevUnlocked() ? INVTEXT("Open / Close Live Editor") : INVTEXT("Open / Close Settings Menu");
					}
					return FText::FromString(Info.Label);
				})
			]
			+ SHorizontalBox::Slot().AutoWidth()
			[
				SNew(SBox).WidthOverride(190.0f)
				[
					SNew(SButton)
					.IsFocusable(false)
					.HAlign(HAlign_Center)
					.ToolTipText(FText::FromString(Info.Tooltip))
					.ContentPadding(FMargin(6.0f, 4.0f))
					.ButtonColorAndOpacity_Lambda([this, SlotIdx]()
					{
						return CapturingKeybindIdx == SlotIdx ? FSlateColor(kBtnActive) : FSlateColor(kBtnInactive);
					})
					.OnClicked_Lambda([this, SlotIdx]()
					{
						CapturingKeybindIdx = SlotIdx;
						SetStatusMessage(FString::Printf(TEXT("Press any KEY or MOUSE BUTTON to bind '%s' (ESC cancels)..."), kKeybindSlots[SlotIdx - 1].Label));
						if (FSlateApplication::IsInitialized())
						{
							FSlateApplication::Get().SetKeyboardFocus(SharedThis(this));
						}
						return FReply::Handled();
					})
					[
						SNew(STextBlock)
						.Font(BtnFont)
						.ColorAndOpacity(FLinearColor::White)
						.Text_Lambda([this, SlotIdx]()
						{
							if (CapturingKeybindIdx == SlotIdx)
							{
								return INVTEXT("[ Press Key / Mouse... ]");
							}
							if (UCupSledSubsystem* Sub = OwnerSubsystem.Get(); IsValid(Sub))
							{
								if (const std::string* Ptr = GetKeybindStringPtr(Sub->GetMutableProfile().Keybinds, SlotIdx))
								{
									return FormatKeyDisplayName(*Ptr);
								}
							}
							return INVTEXT("<Unset>");
						})
					]
				]
			]
		];
	}

	return SNew(SScrollBox)
		+ SScrollBox::Slot().Padding(FMargin(0.0f, 2.0f)) [ MakeSectionTitle(TEXT("KEYBOARD & MOUSE CONTROLS (HOVER FOR ELI5 HELP)")) ]
		+ SScrollBox::Slot().Padding(FMargin(2.0f, 3.0f))
		[
			SNew(STextBlock)
			.Font(FCoreStyle::GetDefaultFontStyle("Regular", 9))
			.AutoWrapText(true)
			.ColorAndOpacity(kTextMuted)
			.Text(INVTEXT("Click any binding button, then press a Keyboard key OR Mouse button (ESC cancels). Works live without restarting."))
		]
		+ SScrollBox::Slot().Padding(FMargin(0.0f, 4.0f)) [ BindRows ]
		+ SScrollBox::Slot().Padding(FMargin(0.0f, 8.0f, 0.0f, 2.0f))
		[
			SNew(SButton)
			.IsFocusable(false)
			.HAlign(HAlign_Center)
			.ButtonColorAndOpacity(kBtnRed)
			.ContentPadding(FMargin(8.0f, 5.0f))
			.OnClicked_Lambda([this]()
			{
				if (UCupSledSubsystem* Sub = OwnerSubsystem.Get(); IsValid(Sub))
				{
					CapturingKeybindIdx = 0;
					Sub->ResetKeybindsToDefaults();
					SetStatusMessage(TEXT("Reset all keybinds to defaults."));
				}
				return FReply::Handled();
			})
			[
				SNew(STextBlock).Font(BtnFont).ColorAndOpacity(FLinearColor::White).Text(INVTEXT("Reset Keybinds to Defaults"))
			]
		];
}

TSharedRef<SWidget> SCupSledLiveEditor::BuildExportProfileTab()
{
	const FSlateFontInfo RegularFont = FCoreStyle::GetDefaultFontStyle("Regular", 10);
	const FSlateFontInfo BtnFont = FCoreStyle::GetDefaultFontStyle("Bold", 10);

	auto ActionBtn = [BtnFont](const FString& Label, const FLinearColor& Color,
	                           TFunction<void()> OnClick) -> TSharedRef<SWidget>
	{
		return SNew(SButton)
			.IsFocusable(false)
			.HAlign(HAlign_Center)
			.ButtonColorAndOpacity(Color)
			.ContentPadding(FMargin(8.0f, 6.0f))
			.OnClicked_Lambda([OnClick]()
			{
				OnClick();
				return FReply::Handled();
			})
			[
				SNew(STextBlock).Font(BtnFont).ColorAndOpacity(FLinearColor::White).Text(FText::FromString(Label))
			];
	};

	return SNew(SScrollBox)
		+ SScrollBox::Slot().Padding(FMargin(0.0f, 2.0f)) [ MakeSectionTitle(TEXT("PROFILE & FINAL BUILD EXPORT")) ]
		+ SScrollBox::Slot().Padding(FMargin(2.0f, 4.0f))
		[
			SNew(STextBlock)
			.Font(RegularFont)
			.AutoWrapText(true)
			.ColorAndOpacity(kTextMuted)
			.Text(FText::FromString(FString::Printf(
				TEXT("Working Profile: %s\nFinal Export: %s\n\nExport includes ALL Feel/Tuning, Audio Volume, HUD Layout/Themes, Vanilla UI Hide toggles, Cart Flips, Grabs, Grinds, Poses, Surface Modifiers, Keybinds, AND Tricksit Cam landmarks!"),
				*UCupSledSubsystem::GetEditorProfileFilePath(),
				*UCupSledSubsystem::GetFinalExportFilePath())))
		]
		+ SScrollBox::Slot().Padding(FMargin(0.0f, 4.0f))
		[
			ActionBtn(TEXT("Save Working Profile (editor_profile.json)"), kBtnInactive, [this]()
			{
				if (auto* Sub = OwnerSubsystem.Get(); IsValid(Sub))
				{
					FString Msg;
					const bool bOk = Sub->SaveEditorProfileToDisk(Msg);
					SetStatusMessage(bOk ? (TEXT("Saved: ") + Msg) : Msg, !bOk);
				}
			})
		]
		+ SScrollBox::Slot().Padding(FMargin(0.0f, 4.0f))
		[
			ActionBtn(TEXT("Reload Working Profile from Disk"), kBtnInactive, [this]()
			{
				if (auto* Sub = OwnerSubsystem.Get(); IsValid(Sub))
				{
					FString Msg;
					const bool bOk = Sub->LoadEditorProfileFromDisk(Msg);
					SyncDynamicWidgets();
					SetStatusMessage(Msg, !bOk);
				}
			})
		]
		+ SScrollBox::Slot().Padding(FMargin(0.0f, 4.0f))
		[
			ActionBtn(TEXT("Export Final JSON File (cupsled_final_export.json)"), kBtnGreen, [this]()
			{
				if (auto* Sub = OwnerSubsystem.Get(); IsValid(Sub))
				{
					FString Msg;
					const bool bOk = Sub->ExportFinalProfileToDisk(Msg);
					SetStatusMessage(bOk ? (TEXT("Exported Final JSON -> ") + Msg) : Msg, !bOk);
				}
			})
		]
		+ SScrollBox::Slot().Padding(FMargin(0.0f, 4.0f))
		[
			ActionBtn(TEXT("Copy Final Export JSON to Clipboard"), kBtnActive, [this]()
			{
				if (auto* Sub = OwnerSubsystem.Get(); IsValid(Sub))
				{
					FString Msg;
					const bool bOk = Sub->ExportFinalProfileToClipboard(Msg);
					SetStatusMessage(Msg, !bOk);
				}
			})
		]
		+ SScrollBox::Slot().Padding(FMargin(0.0f, 4.0f))
		[
			ActionBtn(TEXT("Import Profile / v1-v9 JSON from Clipboard"), kBtnInactive, [this]()
			{
				if (auto* Sub = OwnerSubsystem.Get(); IsValid(Sub))
				{
					FString Msg;
					const bool bOk = Sub->ImportProfileFromClipboard(Msg);
					SyncDynamicWidgets();
					SetStatusMessage(Msg, !bOk);
				}
			})
		]
		+ SScrollBox::Slot().Padding(FMargin(0.0f, 8.0f, 0.0f, 2.0f)) [ MakeSectionTitle(TEXT("PLACED TRICKSIT CAMS & RESPAWN POINTS")) ]
		+ SScrollBox::Slot().Padding(FMargin(0.0f, 3.0f))
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(FMargin(0.0f, 0.0f, 4.0f, 0.0f))
			[
				ActionBtn(TEXT("Spawn Tricksit Cam Here"), kBtnGreen, [this]()
				{
					if (auto* Sub = OwnerSubsystem.Get(); IsValid(Sub))
					{
						if (ACupSledTricksitCamBuildable* Cam = Sub->SpawnTricksitCamForLocalPlayer(TEXT("Tricksit Spot"), 1000, 0); IsValid(Cam))
						{
							RebuildLandmarksList();
							SetStatusMessage(TEXT("Spawned Tricksit Cam ahead of player (click Edit or press E in-world)."));
						}
						else
						{
							SetStatusMessage(TEXT("Could not spawn Tricksit Cam (clients: use Build Gun!)."), true);
						}
					}
				})
			]
			+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(FMargin(0.0f, 0.0f, 4.0f, 0.0f))
			[
				ActionBtn(TEXT("Spawn Respawn Point"), kBtnGreen, [this]()
				{
					if (auto* Sub = OwnerSubsystem.Get(); IsValid(Sub))
					{
						if (ACupSledRespawnPointBuildable* Pt = Sub->SpawnRespawnPointForLocalPlayer(TEXT("Respawn Point"), 1, false); IsValid(Pt))
						{
							RebuildLandmarksList();
							SetStatusMessage(TEXT("Spawned Respawn Point ahead of player (click Edit or press E in-world)."));
						}
						else
						{
							SetStatusMessage(TEXT("Could not spawn Respawn Point (clients: use Build Gun!)."), true);
						}
					}
				})
			]
			+ SHorizontalBox::Slot().AutoWidth()
			[
				ActionBtn(TEXT("Refresh List"), kBtnInactive, [this]()
				{
					RebuildLandmarksList();
					SetStatusMessage(TEXT("Refreshed placed Tricksit Cams & Respawn Points."));
				})
			]
		]
		+ SScrollBox::Slot().Padding(FMargin(0.0f, 2.0f))
		[
			SAssignNew(LandmarksListBox, SVerticalBox)
		]
		+ SScrollBox::Slot().Padding(FMargin(0.0f, 8.0f, 0.0f, 2.0f)) [ MakeSectionTitle(TEXT("RESET TO DEFAULTS")) ]
		+ SScrollBox::Slot().Padding(FMargin(0.0f, 3.0f))
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(FMargin(0.0f, 0.0f, 4.0f, 0.0f))
			[
				ActionBtn(TEXT("Reset Tuning"), kBtnRed, [this]()
				{
					if (auto* Sub = OwnerSubsystem.Get(); IsValid(Sub))
					{
						Sub->ResetTuningToDefaults();
						SetStatusMessage(TEXT("Reset feel, physics, camera & grind tuning to defaults."));
					}
				})
			]
			+ SHorizontalBox::Slot().FillWidth(1.0f)
			[
				ActionBtn(TEXT("Reset Tricks"), kBtnRed, [this]()
				{
					if (auto* Sub = OwnerSubsystem.Get(); IsValid(Sub))
					{
						Sub->ResetTricksToDefaults();
						SyncDynamicWidgets();
						SetStatusMessage(TEXT("Reset cart flips, grabs, grinds, modifiers & body flips to defaults."));
					}
				})
			]
		]
		+ SScrollBox::Slot().Padding(FMargin(0.0f, 3.0f))
		[
			ActionBtn(FString::Printf(TEXT("RESET ALL PROFILE SETTINGS TO %s DEFAULTS"), CUPSLED_MOD_VERSION_STR), kBtnRed, [this]()
			{
				if (auto* Sub = OwnerSubsystem.Get(); IsValid(Sub))
				{
					CapturingKeybindIdx = 0;
					Sub->ResetAllToDefaults();
					SyncDynamicWidgets();
					SetStatusMessage(FString::Printf(TEXT("Reset entire profile to %s defaults."), CUPSLED_MOD_VERSION_STR));
				}
			})
		];
}

TSharedRef<SWidget> SCupSledLiveEditor::BuildNotesTab()
{
	const FSlateFontInfo RegularFont = FCoreStyle::GetDefaultFontStyle("Regular", 9);
	const FSlateFontInfo NotesFont = FCoreStyle::GetDefaultFontStyle("Regular", 10);
	const FSlateFontInfo BtnFont = FCoreStyle::GetDefaultFontStyle("Bold", 9);

	auto NoteBtn = [&](const TCHAR* Label, const FLinearColor& Col, TFunction<void()> OnClickFn) -> TSharedRef<SWidget>
	{
		return SNew(SButton)
			.IsFocusable(false)
			.HAlign(HAlign_Center)
			.ButtonColorAndOpacity(Col)
			.ContentPadding(FMargin(8.0f, 5.0f))
			.OnClicked_Lambda([Fn = MoveTemp(OnClickFn)]()
			{
				Fn();
				return FReply::Handled();
			})
			[
				SNew(STextBlock).Font(BtnFont).ColorAndOpacity(FLinearColor::White).Text(FText::FromString(Label))
			];
	};

	const FString NotesPath = UCupSledSubsystem::GetPlaytestNotesFilePath();

	return SNew(SVerticalBox)
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(FMargin(0.0f, 2.0f, 0.0f, 4.0f))
		[
			MakeSectionTitle(TEXT("PLAYTEST NOTEPAD (AUTO-SAVES TO DISK)"))
		]
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(FMargin(0.0f, 0.0f, 0.0f, 4.0f))
		[
			SNew(SBorder)
			.BorderImage(FCoreStyle::Get().GetBrush("GenericWhiteBox"))
			.BorderBackgroundColor(kBgCard)
			.Padding(FMargin(6.0f, 4.0f))
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()
				[
					SNew(STextBlock)
					.Font(RegularFont)
					.AutoWrapText(true)
					.ColorAndOpacity(kTextMuted)
					.Text(FText::FromString(FString::Printf(
						TEXT("File: %s\nType live while testing — auto-saves after edits, with Save Profile, and on close. Esc returns focus to game."),
						*NotesPath)))
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.0f, 3.0f, 0.0f, 0.0f))
				[
					SNew(STextBlock)
					.Font(RegularFont)
					.ColorAndOpacity(kAccentAmber)
					.Text_Lambda([this]()
					{
						const UCupSledSubsystem* Sub = OwnerSubsystem.Get();
						return IsValid(Sub)
							? FText::FromString(FString::Printf(TEXT("Status: %s"), *Sub->GetPlaytestNotesSaveStatus()))
							: INVTEXT("Status: Unavailable");
					})
				]
			]
		]
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(FMargin(0.0f, 0.0f, 0.0f, 6.0f))
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(FMargin(0.0f, 0.0f, 4.0f, 0.0f))
			[
				NoteBtn(TEXT("+ Stamp (Pos/Spd)"), kBtnActive, [this]()
				{
					if (UCupSledSubsystem* Sub = OwnerSubsystem.Get(); IsValid(Sub))
					{
						const FString Stamp = Sub->BuildPlaytestNoteStamp();
						FString Cur = Sub->GetPlaytestNotesText();
						if (!Cur.IsEmpty() && !Cur.EndsWith(TEXT("\n")))
						{
							Cur += TEXT("\n");
						}
						Cur += Stamp;
						Sub->SetPlaytestNotesText(Cur);
						if (NotesTextBox.IsValid())
						{
							bSyncingNotesText = true;
							NotesTextBox->SetText(FText::FromString(Cur));
							bSyncingNotesText = false;
							if (FSlateApplication::IsInitialized())
							{
								FSlateApplication::Get().SetKeyboardFocus(NotesTextBox, EFocusCause::SetDirectly);
							}
						}
						SetStatusMessage(TEXT("Appended telemetry stamp to playtest notes."));
					}
				})
			]
			+ SHorizontalBox::Slot().AutoWidth().Padding(FMargin(0.0f, 0.0f, 4.0f, 0.0f))
			[
				NoteBtn(TEXT("Save Now"), kBtnGreen, [this]()
				{
					if (UCupSledSubsystem* Sub = OwnerSubsystem.Get(); IsValid(Sub))
					{
						FString Msg;
						const bool bOk = Sub->SavePlaytestNotesToDisk(Msg);
						SetStatusMessage(bOk ? (TEXT("Saved notes -> ") + Msg) : Msg, !bOk);
					}
				})
			]
			+ SHorizontalBox::Slot().AutoWidth().Padding(FMargin(0.0f, 0.0f, 4.0f, 0.0f))
			[
				NoteBtn(TEXT("Reload"), kBtnInactive, [this]()
				{
					if (UCupSledSubsystem* Sub = OwnerSubsystem.Get(); IsValid(Sub))
					{
						const bool bLoaded = Sub->LoadPlaytestNotesFromDisk();
						if (NotesTextBox.IsValid())
						{
							bSyncingNotesText = true;
							NotesTextBox->SetText(FText::FromString(Sub->GetPlaytestNotesText()));
							bSyncingNotesText = false;
						}
						SetStatusMessage(bLoaded ? TEXT("Reloaded playtest notes from disk.") : TEXT("No saved playtest notes file yet."));
					}
				})
			]
			+ SHorizontalBox::Slot().AutoWidth()
			[
				NoteBtn(TEXT("Clear"), kBtnRed, [this]()
				{
					if (UCupSledSubsystem* Sub = OwnerSubsystem.Get(); IsValid(Sub))
					{
						Sub->SetPlaytestNotesText(FString());
						FString Msg;
						Sub->SavePlaytestNotesToDisk(Msg);
						if (NotesTextBox.IsValid())
						{
							bSyncingNotesText = true;
							NotesTextBox->SetText(FText::GetEmpty());
							bSyncingNotesText = false;
						}
						SetStatusMessage(TEXT("Cleared and saved playtest notes."));
					}
				})
			]
		]
		+ SVerticalBox::Slot()
		.FillHeight(1.0f)
		[
			SAssignNew(NotesTextBox, SMultiLineEditableTextBox)
			.Font(NotesFont)
			.AllowMultiLine(true)
			.AutoWrapText(true)
			.RevertTextOnEscape(false)
			.ClearKeyboardFocusOnCommit(false)
			.ModiferKeyForNewLine(EModifierKey::None)
			.BackgroundColor(CupSled::UI::Srgb01ToLinear(0.06, 0.07, 0.09, 1.0f))
			.ForegroundColor(kTextPrimary)
			.FocusedForegroundColor(kTextPrimary)
			.Margin(FMargin(6.0f))
			.HintText(INVTEXT("Write live playtest notes here (bugs, coordinates, feel feedback)... Auto-saves to Saved/FactoryCartSledding/playtest_notes.txt"))
			.OnKeyDownHandler_Lambda([this](const FGeometry& /*MyGeometry*/, const FKeyEvent& InKeyEvent)
			{
				if (InKeyEvent.GetKey() == EKeys::Escape)
				{
					if (UCupSledSubsystem* Sub = OwnerSubsystem.Get(); IsValid(Sub))
					{
						Sub->SavePlaytestNotesIfDirty();
					}
					if (FSlateApplication::IsInitialized())
					{
						FSlateApplication::Get().SetAllUserFocusToGameViewport();
					}
					return FReply::Handled();
				}
				return FReply::Unhandled();
			})
			.OnTextChanged_Lambda([this](const FText& NewText)
			{
				if (bSyncingNotesText)
				{
					return;
				}
				if (UCupSledSubsystem* Sub = OwnerSubsystem.Get(); IsValid(Sub))
				{
					Sub->SetPlaytestNotesText(NewText.ToString());
				}
			})
		];
}

TSharedRef<SWidget> SCupSledLiveEditor::BuildHelpTab()
{
	const FSlateFontInfo RegularFont = FCoreStyle::GetDefaultFontStyle("Regular", 10);
	const FSlateFontInfo BoldFont = FCoreStyle::GetDefaultFontStyle("Bold", 10);
	const FSlateFontInfo HintFont = FCoreStyle::GetDefaultFontStyle("Regular", 9);

	auto KeyStr = [this](const FKey& K, const TCHAR* Fallback) -> FString
	{
		if (!K.IsValid())
		{
			return FString(Fallback);
		}
		const FString Disp = K.GetDisplayName().ToString();
		return Disp.IsEmpty() ? FString(Fallback) : Disp;
	};

	auto MakeHelpCard = [this, BoldFont, RegularFont](const FString& Title,
	                                                  TFunction<FString()> BodyFn) -> TSharedRef<SWidget>
	{
		return SNew(SBorder)
			.BorderImage(FCoreStyle::Get().GetBrush("GenericWhiteBox"))
			.BorderBackgroundColor(kBgCard)
			.Padding(FMargin(8.0f, 6.0f))
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.0f, 0.0f, 0.0f, 3.0f))
				[
					SNew(STextBlock)
					.Font(BoldFont)
					.ColorAndOpacity(kAccentAmber)
					.Text(FText::FromString(Title))
				]
				+ SVerticalBox::Slot().AutoHeight()
				[
					SNew(STextBlock)
					.Font(RegularFont)
					.ColorAndOpacity(kTextPrimary)
					.AutoWrapText(true)
					.Text_Lambda([BodyFn]() { return FText::FromString(BodyFn()); })
				]
			];
	};

	return SNew(SScrollBox)
		+ SScrollBox::Slot().Padding(FMargin(0.0f, 2.0f))
		[
			MakeSectionTitle(TEXT("SLEDDING CONTROLS & TRICKS GUIDE"))
		]
		+ SScrollBox::Slot().Padding(FMargin(0.0f, 4.0f))
		[
			SNew(SButton)
			.IsFocusable(false)
			.HAlign(HAlign_Center)
			.ContentPadding(FMargin(8.0f, 6.0f))
			.ButtonColorAndOpacity_Lambda([this]()
			{
				const UCupSledSubsystem* Sub = OwnerSubsystem.Get();
				return (IsValid(Sub) && Sub->GetActiveProfile().HudStyle.bShowControlsOverlay)
					? FSlateColor(kBtnGreen)
					: FSlateColor(kBtnInactive);
			})
			.OnClicked_Lambda([this]()
			{
				if (UCupSledSubsystem* Sub = OwnerSubsystem.Get(); IsValid(Sub))
				{
					auto& Hud = Sub->GetMutableProfile().HudStyle;
					Hud.bShowControlsOverlay = !Hud.bShowControlsOverlay;
					Sub->NotifyHudStyleModified();
					SetStatusMessage(Hud.bShowControlsOverlay
						? TEXT("In-ride Controls & Hints overlay enabled.")
						: TEXT("In-ride Controls & Hints overlay hidden."));
				}
				return FReply::Handled();
			})
			[
				SNew(STextBlock)
				.Font(BoldFont)
				.ColorAndOpacity(FLinearColor::White)
				.Text_Lambda([this, KeyStr]()
				{
					const UCupSledSubsystem* Sub = OwnerSubsystem.Get();
					const bool bOn = IsValid(Sub) && Sub->GetActiveProfile().HudStyle.bShowControlsOverlay;
					const FString KHints = IsValid(Sub) ? KeyStr(Sub->GetResolvedKeybinds().ToggleControlsHints, TEXT("F6")) : TEXT("F6");
					return FText::FromString(FString::Printf(
						TEXT("In-Ride Controls Overlay [%s]: %s (Click to Toggle)"),
						*KHints,
						bOn ? TEXT("ON") : TEXT("OFF")));
				})
			]
		]
		+ SScrollBox::Slot().Padding(FMargin(0.0f, 3.0f))
		[
			MakeHelpCard(TEXT("Carving, Pumping & Quick Sled"), [this, KeyStr]()
			{
				const UCupSledSubsystem* Sub = OwnerSubsystem.Get();
				if (!IsValid(Sub)) return FString();
				const auto& K = Sub->GetResolvedKeybinds();
				return FString::Printf(
					TEXT("[%s] Enter/Stow sled straight from hands or inventory (press again to stow back).\n[%s/%s] Skate forward / Brake & reverse.\n[%s/%s] Carve left & right onto your blade edge.\n[%s] Pump downhill for speed, stomp small humps, or exit quarter-pipe decks."),
					*KeyStr(K.QuickMountSled, TEXT("E")),
					*KeyStr(K.ThrottleFwd, TEXT("W")),
					*KeyStr(K.BrakeBack, TEXT("S")),
					*KeyStr(K.SteerLeft, TEXT("A")),
					*KeyStr(K.SteerRight, TEXT("D")),
					*KeyStr(K.LeanForward, TEXT("Shift")));
			})
		]
		+ SScrollBox::Slot().Padding(FMargin(0.0f, 3.0f))
		[
			MakeHelpCard(TEXT("Air Tricks, Cart Flips & Grabs"), [this, KeyStr]()
			{
				const UCupSledSubsystem* Sub = OwnerSubsystem.Get();
				if (!IsValid(Sub)) return FString();
				const auto& K = Sub->GetResolvedKeybinds();
				return FString::Printf(
					TEXT("[%s] Tap to Ollie / jump; hold in air + [%s/%s/%s/%s] to spin 180/360/540/720 or Front/Backflip.\n[%s] Hold in air for a sideways Barrel Roll.\n[%s] + Mouse Direction in air: Cart Flip (release before landing to Catch!).\n[%s] + Mouse Direction in air: Pioneer Air Grab poses."),
					*KeyStr(K.Ollie, TEXT("Space")),
					*KeyStr(K.ThrottleFwd, TEXT("W")),
					*KeyStr(K.BrakeBack, TEXT("S")),
					*KeyStr(K.AirYawLeft, TEXT("A")),
					*KeyStr(K.AirYawRight, TEXT("D")),
					*KeyStr(K.BarrelRoll, TEXT("F")),
					*KeyStr(K.FlipTrickModifier, TEXT("LMB")),
					*KeyStr(K.GrabModifier, TEXT("RMB")));
			})
		]
		+ SScrollBox::Slot().Padding(FMargin(0.0f, 3.0f))
		[
			MakeHelpCard(TEXT("Grinds, Vert Halfpipes & Switch"), [this, KeyStr]()
			{
				const UCupSledSubsystem* Sub = OwnerSubsystem.Get();
				if (!IsValid(Sub)) return FString();
				const auto& K = Sub->GetResolvedKeybinds();
				return FString::Printf(
					TEXT("[%s] + Mouse Direction near pipes, beams, rails, hypertubes, or belts to lock on and grind.\nQuarter-Pipes & Ramps: Ride straight up steep faces to launch into Vert air; hold [%s] near the coping to pop out onto the top deck.\n[%s] + Mouse Circle on ground: Revert 180\u00B0 into Switch stance for bonus trick points!"),
					*KeyStr(K.GrindReady, TEXT("Ctrl")),
					*KeyStr(K.LeanForward, TEXT("Shift")),
					*KeyStr(K.FlipTrickModifier, TEXT("LMB")));
			})
		]
		+ SScrollBox::Slot().Padding(FMargin(0.0f, 3.0f))
		[
			MakeHelpCard(TEXT("Camera & Course Respawns"), [this, KeyStr]()
			{
				const UCupSledSubsystem* Sub = OwnerSubsystem.Get();
				if (!IsValid(Sub)) return FString();
				const auto& K = Sub->GetResolvedKeybinds();
				return FString::Printf(
					TEXT("[%s] + Mouse: Orbit camera | Scroll Wheel: Zoom | [V]: Reset chase cam.\n[%s] Tap to warp to last checkpoint; hold 0.55s to warp to Summit Start (or use /respawn and /top in chat).\n[%s] Toggle this menu | [%s] Toggle compact in-ride controls HUD."),
					*KeyStr(K.CameraOrbit, TEXT("MMB")),
					*KeyStr(K.QuickRespawn, TEXT("R")),
					*KeyStr(K.ToggleEditor, TEXT("F7")),
					*KeyStr(K.ToggleControlsHints, TEXT("F6")));
			})
		]
		+ SScrollBox::Slot().Padding(FMargin(2.0f, 6.0f))
		[
			SNew(STextBlock)
			.Font(HintFont)
			.AutoWrapText(true)
			.ColorAndOpacity(kTextMuted)
			.Text(INVTEXT("Tip: Use the UI & Audio and Keybinds tabs above to customize your HUD layout, volume, vanilla UI hiding, and controls, then click Save Settings."))
		];
}
#endif
