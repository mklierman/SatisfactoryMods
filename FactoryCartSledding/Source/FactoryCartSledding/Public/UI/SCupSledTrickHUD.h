#pragma once

#include "CoreMinimal.h"

#if !UE_SERVER
#include "Widgets/SCompoundWidget.h"
#include "Widgets/SOverlay.h"

class SBorder;
class SBox;
class STextBlock;
class UCupSledSubsystem;

namespace CupSled::Core
{
struct FSledHudStyleConfig;
}

/**
 * Customizable, anchorable, drag-movable in-game Tricks HUD overlay (zero card chrome by default,
 * click-through during riding, interactively draggable in HUD Edit Mode).
 */
class SCupSledTrickHUD : public SCompoundWidget
{
  public:
	SLATE_BEGIN_ARGS(SCupSledTrickHUD)
	{
	}
	SLATE_ARGUMENT(TWeakObjectPtr<UCupSledSubsystem>, Subsystem)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	virtual void Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime) override;
	virtual FReply OnMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual FReply OnMouseMove(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual FReply OnMouseButtonUp(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual void OnMouseCaptureLost(const FCaptureLostEvent& CaptureLostEvent) override;
	virtual FCursorReply OnCursorQuery(const FGeometry& MyGeometry, const FPointerEvent& CursorEvent) const override;

  private:
	void ApplyStyle(const CupSled::Core::FSledHudStyleConfig& Style, bool bDragMode);
	void ReleaseDragCapture();

	EVisibility GetHUDRootVisibility() const;
	EVisibility GetDragSurfaceVisibility() const;
	FSlateColor GetDragFrameColor() const;
	FMargin GetDragFramePadding() const;
	FSlateColor GetCardBgColor() const;
	FMargin GetCardPadding() const;
	EVisibility GetDragHintVisibility() const;

	FText GetLandmarkBannerText() const;
	EVisibility GetLandmarkBannerVisibility() const;
	FText GetPrimaryScoreText() const;
	EVisibility GetPrimaryScoreVisibility() const;
	FSlateColor GetPrimaryScoreColor() const;
	FText GetTrickChainText() const;
	EVisibility GetTrickChainVisibility() const;
	FSlateColor GetChainColor() const;
	FSlateColor GetAccentColor() const;
	FText GetSpeedText() const;
	EVisibility GetSpeedVisibility() const;
	TOptional<float> GetGraceBarPercent() const;
	EVisibility GetGraceBarVisibility() const;
	FText GetSwitchBadgeText() const;
	EVisibility GetSwitchBadgeVisibility() const;
	FSlateColor GetSwitchBadgeColor() const;
	EVisibility GetControlsOverlayVisibility() const;
	FText GetControlsOverlayHeaderText() const;
	FText GetControlsOverlayBodyText() const;
	FText GetRespawnHoldText() const;
	EVisibility GetRespawnHoldVisibility() const;
	EVisibility GetBalanceMeterVisibility() const;
	FSlateColor GetBalanceNeedleColor() const;

	TWeakObjectPtr<UCupSledSubsystem> OwnerSubsystem;
	SOverlay::FOverlaySlot* HudOverlaySlot = nullptr;
	TSharedPtr<SBorder> HudDragBorder;
	TSharedPtr<SBorder> HudCardBorder;
	TSharedPtr<SBox> BalanceMeterBox;
	TSharedPtr<SBorder> BalanceNeedleBorder;
	TSharedPtr<STextBlock> LandmarkTextBlock;
	TSharedPtr<STextBlock> PrimaryScoreTextBlock;
	TSharedPtr<STextBlock> TrickChainTextBlock;
	TSharedPtr<SBorder> SwitchBadgeBorder;
	TSharedPtr<STextBlock> SwitchBadgeTextBlock;
	TSharedPtr<STextBlock> RespawnHoldTextBlock;
	TSharedPtr<SBorder> ControlsOverlayBorder;
	TSharedPtr<STextBlock> ControlsHeaderTextBlock;
	TSharedPtr<STextBlock> ControlsBodyTextBlock;
	TSharedPtr<STextBlock> SpeedTextBlock;
	TSharedPtr<STextBlock> DragHintTextBlock;
	TSharedPtr<SBox> GraceBarSizeBox;

	uint32 LastAppliedRevision = 0;
	bool bLastDragMode = false;
	bool bDragging = false;
	int32 DragPointerUserIndex = 0;
	uint32 DragPointerIndex = 0;
	FVector2D DragLastScreenPos = FVector2D::ZeroVector;
};
#endif
