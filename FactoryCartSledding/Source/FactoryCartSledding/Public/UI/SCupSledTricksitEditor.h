#pragma once

#include "CoreMinimal.h"

#if !UE_SERVER
#include "Widgets/SCompoundWidget.h"

class ACupSledTricksitCamBuildable;
class SEditableTextBox;
class UCupSledSubsystem;

/**
 * Clean, outlined-Sans configuration dialog for placed Tricksit Cam landmarks.
 */
class SCupSledTricksitEditor : public SCompoundWidget
{
  public:
	SLATE_BEGIN_ARGS(SCupSledTricksitEditor)
	{
	}
	SLATE_ARGUMENT(TWeakObjectPtr<UCupSledSubsystem>, Subsystem)
	SLATE_ARGUMENT(TWeakObjectPtr<ACupSledTricksitCamBuildable>, Target)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
	virtual bool SupportsKeyboardFocus() const override
	{
		return true;
	}
	virtual FReply OnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent) override;

  private:
	FReply HandleSaveClicked();
	FReply HandleDeleteClicked();
	FReply HandleCancelClicked();

	FSlateColor GetConditionButtonColor(uint8 ConditionIdx) const;
	FSlateColor GetGapRoleButtonColor(uint8 RoleIdx) const;
	FSlateColor GetHiddenToggleButtonColor() const;
	EVisibility GetGapTagVisibility() const;

	TWeakObjectPtr<UCupSledSubsystem> OwnerSubsystem;
	TWeakObjectPtr<ACupSledTricksitCamBuildable> TargetBuildable;

	TSharedPtr<SEditableTextBox> NameBox;
	TSharedPtr<SEditableTextBox> BonusPointsBox;
	TSharedPtr<SEditableTextBox> RadiusMetersBox;
	TSharedPtr<SEditableTextBox> CooldownBox;
	TSharedPtr<SEditableTextBox> VisibleDistMetersBox;
	TSharedPtr<SEditableTextBox> GapTagBox;

	FString DraftName;
	FString DraftBonusPoints;
	FString DraftRadiusM;
	FString DraftCooldown;
	FString DraftVisibleDistM;
	FString DraftGapTag;
	bool bDraftHiddenUntilDiscovered = false;

	uint8 SelectedCondition = 0;
	uint8 SelectedGapRole = 0;
};
#endif
