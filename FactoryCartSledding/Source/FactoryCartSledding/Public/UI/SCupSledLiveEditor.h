#pragma once

#include "CoreMinimal.h"

#if !UE_SERVER
#include "Widgets/SCompoundWidget.h"

class SButton;
class SEditableTextBox;
class SMultiLineEditableTextBox;
template <typename OptionType> class SComboBox;
class SWidget;
class UCupSledSubsystem;

namespace CupSled::Core
{
enum class EPioneerPoseId : uint8;
struct FCartFlipTrickDef;
struct FFlipTrickConfig;
struct FGrabTrickDef;
struct FGrindSurfaceModifier;
struct FGrindTrickDef;
struct FTrickVisualSpec;
}

/**
 * Right-docked live tuning, trick, pose, keybind, and export editor dashboard
 * opened via F7 or `FactoryCartSledding.Editor` while driving or testing sled mechanics.
 */
class SCupSledLiveEditor : public SCompoundWidget
{
  public:
	SLATE_BEGIN_ARGS(SCupSledLiveEditor)
	{
	}
	SLATE_ARGUMENT(TWeakObjectPtr<UCupSledSubsystem>, Subsystem)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	bool IsDrawerHovered() const;
	bool IsCapturingKeybind() const
	{
		return CapturingKeybindIdx != 0;
	}

	virtual bool SupportsKeyboardFocus() const override
	{
		return true;
	}
	virtual FReply OnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent) override;
	virtual FReply OnPreviewMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;

  private:
	enum class EEditorTab : uint8
	{
		FeelTuning = 0,
		CartFlips,
		AirGrabs,
		GrindsMods,
		BodyFlips,
		HudAudio,
		Keybinds,
		ExportProfile,
		Notes,
		Help
	};

	TSharedRef<SWidget> BuildHeaderWidget();
	TSharedRef<SWidget> BuildTabBarWidget();
	TSharedRef<SWidget> BuildFooterWidget();

	TSharedRef<SWidget> BuildFeelTuningTab();
	TSharedRef<SWidget> BuildCartFlipsTab();
	TSharedRef<SWidget> BuildAirGrabsTab();
	TSharedRef<SWidget> BuildGrindsModsTab();
	TSharedRef<SWidget> BuildBodyFlipsTab();
	TSharedRef<SWidget> BuildHudAudioTab();
	TSharedRef<SWidget> BuildKeybindsTab();
	TSharedRef<SWidget> BuildExportProfileTab();
	TSharedRef<SWidget> BuildNotesTab();
	TSharedRef<SWidget> BuildHelpTab();

	TSharedRef<SWidget> MakeSectionTitle(const FString& Title) const;
	TSharedRef<SWidget> MakeDoubleParamRow(const FString& Label, const FString& Tooltip, TFunction<double()> Getter,
	                                       TFunction<void(double)> Setter, double MinVal, double MaxVal, double Step,
	                                       int32 MaxFracDigits = 2);
	TSharedRef<SWidget> MakeBoolParamRow(const FString& Label, const FString& Tooltip, TFunction<bool()> Getter,
	                                     TFunction<void(bool)> Setter);
	TSharedRef<SWidget> MakeLivePreviewBar(uint8 PreviewKind);
	TSharedRef<SWidget> MakePosePickerRow(uint8 TabKind, TSharedPtr<SComboBox<TSharedPtr<uint8>>>& OutCombo,
	                                      TFunction<void(CupSled::Core::EPioneerPoseId)> OnPosePicked);
	TSharedRef<SWidget> MakeTrickVisualRows(TFunction<CupSled::Core::FTrickVisualSpec*()> GetVisualFn);

	CupSled::Core::FGrabTrickDef* GetSelectedGrab() const;
	CupSled::Core::FGrindTrickDef* GetSelectedGrind() const;
	CupSled::Core::FCartFlipTrickDef* GetSelectedCartFlip() const;
	TSharedPtr<uint8> FindPoseOption(uint8 PoseVal) const;
	FString GetSelectedPoseLabel(uint8 TabKind) const;
	void StepPoseSelection(uint8 TabKind, int32 Delta);

	void SyncDynamicWidgets();
	void RebuildLandmarksList();
	void SetStatusMessage(const FString& Msg, bool bIsError = false);
	void NotifyTrickOrProfileEdited();
	void CommitBindingKey(const struct FKey& Key);
	void HandleTitleClick();
	void SubmitDevPasscode(const FString& Candidate);
	bool IsDevUnlocked() const;

	TWeakObjectPtr<UCupSledSubsystem> OwnerSubsystem;
	TSharedPtr<SWidget> DrawerWidget;

	EEditorTab ActiveTab = EEditorTab::Help;
	uint8 SelectedCartFlipId = 44; // Default to Kickflip
	uint8 SelectedGrabId = 2;
	uint8 SelectedGrindId = 22;
	uint8 CapturingKeybindIdx = 0; // 0 = none, 1..19 = active keybind slot
	bool bShowAdvancedPhysics = false;
	bool bShowDevPasswordPrompt = false;
	int32 TitleUnlockClickCount = 0;
	double LastTitleUnlockClickTimeSec = 0.0;

	FString StatusMessage = TEXT("Ready (F7 toggles panel; click outside drawer to drive)");
	bool bStatusIsError = false;

	TArray<TSharedPtr<uint8>> PoseOptions;
	TSharedPtr<SComboBox<TSharedPtr<uint8>>> GrabPoseCombo;
	TSharedPtr<SComboBox<TSharedPtr<uint8>>> GrindPoseCombo;
	TSharedPtr<SComboBox<TSharedPtr<uint8>>> CartFlipPoseCombo;

	TSharedPtr<SEditableTextBox> GrabNameBox;
	TSharedPtr<SEditableTextBox> GrindNameBox;
	TSharedPtr<SEditableTextBox> CartFlipNameBox;
	TSharedPtr<SEditableTextBox> SurfacePrefixBoxes[5];
	TSharedPtr<SEditableTextBox> FlipNameBoxes[7];
	TSharedPtr<SVerticalBox> LandmarksListBox;
	TSharedPtr<SMultiLineEditableTextBox> NotesTextBox;
	TSharedPtr<SEditableTextBox> DevPasswordBox;
	bool bSyncingNotesText = false;
};
#endif
