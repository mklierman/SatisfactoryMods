#pragma once

#include "CoreMinimal.h"

#if !UE_SERVER
#include "Widgets/SCompoundWidget.h"

class ACupSledRespawnPointBuildable;
class SEditableTextBox;
class UCupSledSubsystem;

/**
 * Configuration modal for placed Respawn Point / Summit Start course buildables.
 */
class SCupSledRespawnEditor : public SCompoundWidget
{
  public:
	SLATE_BEGIN_ARGS(SCupSledRespawnEditor)
	{
	}
	SLATE_ARGUMENT(TWeakObjectPtr<UCupSledSubsystem>, Subsystem)
	SLATE_ARGUMENT(TWeakObjectPtr<ACupSledRespawnPointBuildable>, Target)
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
	FSlateColor GetSummitToggleButtonColor() const;

	TWeakObjectPtr<UCupSledSubsystem> OwnerSubsystem;
	TWeakObjectPtr<ACupSledRespawnPointBuildable> TargetPoint;

	TSharedPtr<SEditableTextBox> NameBox;
	TSharedPtr<SEditableTextBox> OrderIndexBox;
	TSharedPtr<SEditableTextBox> VisibleDistMetersBox;

	FString DraftPointName;
	FString DraftOrderIndex;
	FString DraftVisibleDistM;
	bool bDraftIsSummitStart = false;
};
#endif
