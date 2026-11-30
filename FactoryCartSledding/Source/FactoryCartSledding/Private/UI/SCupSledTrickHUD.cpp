#include "UI/SCupSledTrickHUD.h"

#if !UE_SERVER
#include "Brushes/SlateNoResource.h"
#include "Core/SledHudConfig.h"
#include "CupSledSubsystem.h"
#include "Framework/Application/SlateApplication.h"
#include "Input/CursorReply.h"
#include "Input/Reply.h"
#include "InputCoreTypes.h"
#include "Rendering/SlateRenderTransform.h"
#include "Styling/CoreStyle.h"
#include "UI/CupSledUiColors.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Notifications/SProgressBar.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

namespace
{
FSlateFontInfo MakeOutlinedFont(const FName& Typeface, int32 SizePt, int32 OutlinePx)
{
	FSlateFontInfo Font = FCoreStyle::GetDefaultFontStyle(Typeface, SizePt);
	Font.OutlineSettings = FFontOutlineSettings(OutlinePx, FLinearColor::Black);
	return Font;
}

void AnchorToAlignments(CupSled::Core::EHudAnchorPreset Anchor, EHorizontalAlignment& OutH, EVerticalAlignment& OutV)
{
	using EAnchor = CupSled::Core::EHudAnchorPreset;
	switch (Anchor)
	{
	case EAnchor::TopLeft:
		OutH = HAlign_Left;
		OutV = VAlign_Top;
		break;
	case EAnchor::TopCenter:
		OutH = HAlign_Center;
		OutV = VAlign_Top;
		break;
	case EAnchor::TopRight:
		OutH = HAlign_Right;
		OutV = VAlign_Top;
		break;
	case EAnchor::CenterLeft:
		OutH = HAlign_Left;
		OutV = VAlign_Center;
		break;
	case EAnchor::Center:
		OutH = HAlign_Center;
		OutV = VAlign_Center;
		break;
	case EAnchor::CenterRight:
		OutH = HAlign_Right;
		OutV = VAlign_Center;
		break;
	case EAnchor::BottomLeft:
		OutH = HAlign_Left;
		OutV = VAlign_Bottom;
		break;
	case EAnchor::BottomRight:
		OutH = HAlign_Right;
		OutV = VAlign_Bottom;
		break;
	case EAnchor::BottomCenter:
	default:
		OutH = HAlign_Center;
		OutV = VAlign_Bottom;
		break;
	}
}
} // namespace

void SCupSledTrickHUD::Construct(const FArguments& InArgs)
{
	OwnerSubsystem = InArgs._Subsystem;
	SetVisibility(TAttribute<EVisibility>::CreateSP(this, &SCupSledTrickHUD::GetHUDRootVisibility));

	static const FSlateNoResource kEmptyBrush;

	ChildSlot
	[
		SNew(SOverlay)
		+ SOverlay::Slot()
		.Expose(HudOverlaySlot)
		.HAlign(HAlign_Center)
		.VAlign(VAlign_Bottom)
		.Padding(FMargin(16.0f))
		[
			SAssignNew(HudDragBorder, SBorder)
			.Visibility(this, &SCupSledTrickHUD::GetDragSurfaceVisibility)
			.BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
			.BorderBackgroundColor(this, &SCupSledTrickHUD::GetDragFrameColor)
			.Padding(this, &SCupSledTrickHUD::GetDragFramePadding)
			[
				SAssignNew(HudCardBorder, SBorder)
				.Visibility(EVisibility::SelfHitTestInvisible)
				.BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
				.BorderBackgroundColor(this, &SCupSledTrickHUD::GetCardBgColor)
				.Padding(this, &SCupSledTrickHUD::GetCardPadding)
				[
					SNew(SVerticalBox)
					.Visibility(EVisibility::SelfHitTestInvisible)

					+ SVerticalBox::Slot()
					.AutoHeight()
					.HAlign(HAlign_Center)
					.Padding(FMargin(0.0f, 0.0f, 0.0f, 4.0f))
					[
						SAssignNew(BalanceMeterBox, SBox)
						.Visibility(this, &SCupSledTrickHUD::GetBalanceMeterVisibility)
						.WidthOverride(220.0f)
						.HeightOverride(14.0f)
						[
							SNew(SBorder)
							.BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
							.BorderBackgroundColor(CupSled::UI::Srgb01ToLinear(0.06, 0.07, 0.10, 0.85f))
							.Padding(FMargin(1.0f))
							[
								SNew(SOverlay)
								+ SOverlay::Slot()
								.HAlign(HAlign_Center)
								.VAlign(VAlign_Fill)
								[
									SNew(SBox)
									.WidthOverride(28.0f)
									[
										SNew(SBorder)
										.BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
										.BorderBackgroundColor(CupSled::UI::Srgb01ToLinear(0.18, 0.85, 0.42, 0.55f))
									]
								]
								+ SOverlay::Slot()
								.HAlign(HAlign_Center)
								.VAlign(VAlign_Fill)
								[
									SNew(SBox)
									.WidthOverride(6.0f)
									[
										SAssignNew(BalanceNeedleBorder, SBorder)
										.BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
										.BorderBackgroundColor(this, &SCupSledTrickHUD::GetBalanceNeedleColor)
									]
								]
							]
						]
					]

					+ SVerticalBox::Slot()
					.AutoHeight()
					.HAlign(HAlign_Center)
					.Padding(FMargin(0.0f, 0.0f, 0.0f, 4.0f))
					[
						SAssignNew(LandmarkTextBlock, STextBlock)
						.Visibility(this, &SCupSledTrickHUD::GetLandmarkBannerVisibility)
						.Font(MakeOutlinedFont("Bold", 20, 2))
						.ColorAndOpacity(this, &SCupSledTrickHUD::GetAccentColor)
						.Justification(ETextJustify::Center)
						.Text(this, &SCupSledTrickHUD::GetLandmarkBannerText)
					]

					+ SVerticalBox::Slot()
					.AutoHeight()
					.HAlign(HAlign_Center)
					[
						SAssignNew(PrimaryScoreTextBlock, STextBlock)
						.Visibility(this, &SCupSledTrickHUD::GetPrimaryScoreVisibility)
						.Font(MakeOutlinedFont("Bold", 28, 3))
						.ColorAndOpacity(this, &SCupSledTrickHUD::GetPrimaryScoreColor)
						.Justification(ETextJustify::Center)
						.Text(this, &SCupSledTrickHUD::GetPrimaryScoreText)
					]

					+ SVerticalBox::Slot()
					.AutoHeight()
					.HAlign(HAlign_Center)
					.Padding(FMargin(0.0f, 2.0f, 0.0f, 0.0f))
					[
						SAssignNew(TrickChainTextBlock, STextBlock)
						.Visibility(this, &SCupSledTrickHUD::GetTrickChainVisibility)
						.Font(MakeOutlinedFont("Bold", 18, 2))
						.ColorAndOpacity(this, &SCupSledTrickHUD::GetChainColor)
						.Justification(ETextJustify::Center)
						.Text(this, &SCupSledTrickHUD::GetTrickChainText)
					]

					+ SVerticalBox::Slot()
					.AutoHeight()
					.HAlign(HAlign_Center)
					.Padding(FMargin(0.0f, 4.0f, 0.0f, 0.0f))
					[
						SAssignNew(GraceBarSizeBox, SBox)
						.Visibility(this, &SCupSledTrickHUD::GetGraceBarVisibility)
						.WidthOverride(220.0f)
						.HeightOverride(6.0f)
						[
							SNew(SBorder)
							.BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
							.BorderBackgroundColor(FLinearColor(0.0f, 0.0f, 0.0f, 0.85f))
							.Padding(FMargin(1.0f))
							[
								SNew(SProgressBar)
								.BorderPadding(FVector2D::ZeroVector)
								.BackgroundImage(&kEmptyBrush)
								.FillImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
								.FillColorAndOpacity(this, &SCupSledTrickHUD::GetAccentColor)
								.Percent(this, &SCupSledTrickHUD::GetGraceBarPercent)
							]
						]
					]

					+ SVerticalBox::Slot()
					.AutoHeight()
					.HAlign(HAlign_Center)
					.Padding(FMargin(0.0f, 3.0f, 0.0f, 0.0f))
					[
						SAssignNew(SpeedTextBlock, STextBlock)
						.Visibility(this, &SCupSledTrickHUD::GetSpeedVisibility)
						.Font(MakeOutlinedFont("Bold", 16, 2))
						.ColorAndOpacity(this, &SCupSledTrickHUD::GetAccentColor)
						.Justification(ETextJustify::Center)
						.Text(this, &SCupSledTrickHUD::GetSpeedText)
					]

					+ SVerticalBox::Slot()
					.AutoHeight()
					.HAlign(HAlign_Center)
					.Padding(FMargin(0.0f, 4.0f, 0.0f, 0.0f))
					[
						SAssignNew(SwitchBadgeBorder, SBorder)
						.Visibility(this, &SCupSledTrickHUD::GetSwitchBadgeVisibility)
						.BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
						.BorderBackgroundColor(CupSled::UI::Srgb01ToLinear(0.04, 0.07, 0.11, 0.84f))
						.Padding(FMargin(10.0f, 3.0f))
						[
							SAssignNew(SwitchBadgeTextBlock, STextBlock)
							.Font(MakeOutlinedFont("Bold", 15, 2))
							.ColorAndOpacity(this, &SCupSledTrickHUD::GetSwitchBadgeColor)
							.Justification(ETextJustify::Center)
							.Text(this, &SCupSledTrickHUD::GetSwitchBadgeText)
						]
					]

					+ SVerticalBox::Slot()
					.AutoHeight()
					.HAlign(HAlign_Center)
					.Padding(FMargin(0.0f, 3.0f, 0.0f, 0.0f))
					[
						SAssignNew(RespawnHoldTextBlock, STextBlock)
						.Visibility(this, &SCupSledTrickHUD::GetRespawnHoldVisibility)
						.Font(MakeOutlinedFont("Bold", 13, 2))
						.ColorAndOpacity(CupSled::UI::Srgb01ToLinear(1.0, 0.84, 0.24, 1.0f))
						.Justification(ETextJustify::Center)
						.Text(this, &SCupSledTrickHUD::GetRespawnHoldText)
					]

					+ SVerticalBox::Slot()
					.AutoHeight()
					.HAlign(HAlign_Center)
					.Padding(FMargin(0.0f, 4.0f, 0.0f, 0.0f))
					[
						SAssignNew(DragHintTextBlock, STextBlock)
						.Visibility(this, &SCupSledTrickHUD::GetDragHintVisibility)
						.Font(MakeOutlinedFont("Bold", 10, 1))
						.ColorAndOpacity(CupSled::UI::Srgb01ToLinear(0.98, 0.72, 0.24, 1.0f))
						.Justification(ETextJustify::Center)
						.Text(INVTEXT("[ DRAG HUD TO MOVE ]"))
					]
				]
			]
		]

		+ SOverlay::Slot()
		.HAlign(HAlign_Left)
		.VAlign(VAlign_Bottom)
		.Padding(FMargin(22.0f))
		[
			SAssignNew(ControlsOverlayBorder, SBorder)
			.Visibility(this, &SCupSledTrickHUD::GetControlsOverlayVisibility)
			.BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
			.BorderBackgroundColor(CupSled::UI::Srgb01ToLinear(0.03, 0.04, 0.07, 0.72f))
			.Padding(FMargin(12.0f, 8.0f))
			[
				SNew(SVerticalBox)
				.Visibility(EVisibility::HitTestInvisible)
				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(FMargin(0.0f, 0.0f, 0.0f, 3.0f))
				[
					SAssignNew(ControlsHeaderTextBlock, STextBlock)
					.Font(MakeOutlinedFont("Bold", 11, 1))
					.ColorAndOpacity(CupSled::UI::Srgb01ToLinear(1.0, 0.72, 0.18, 1.0f))
					.Text(this, &SCupSledTrickHUD::GetControlsOverlayHeaderText)
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				[
					SAssignNew(ControlsBodyTextBlock, STextBlock)
					.Font(MakeOutlinedFont("Regular", 10, 1))
					.ColorAndOpacity(CupSled::UI::Srgb01ToLinear(0.93, 0.95, 0.99, 1.0f))
					.Text(this, &SCupSledTrickHUD::GetControlsOverlayBodyText)
				]
			]
		]
	];

	if (const UCupSledSubsystem* Sub = OwnerSubsystem.Get(); IsValid(Sub))
	{
		ApplyStyle(Sub->GetActiveProfile().HudStyle, Sub->IsHudDragEditMode());
		LastAppliedRevision = Sub->GetHudStyleRevision();
		bLastDragMode = Sub->IsHudDragEditMode();
	}
}

void SCupSledTrickHUD::ApplyStyle(const CupSled::Core::FSledHudStyleConfig& Style, bool bDragMode)
{
	if (HudOverlaySlot != nullptr)
	{
		EHorizontalAlignment H = HAlign_Center;
		EVerticalAlignment V = VAlign_Bottom;
		AnchorToAlignments(Style.Anchor, H, V);
		HudOverlaySlot->SetHorizontalAlignment(H);
		HudOverlaySlot->SetVerticalAlignment(V);
	}

	if (HudDragBorder.IsValid())
	{
		HudDragBorder->SetRenderTransform(
		    FSlateRenderTransform(FVector2D(static_cast<float>(Style.OffsetX), static_cast<float>(Style.OffsetY))));
		const float EffectiveOpacity =
		    bDragMode ? FMath::Max(0.45f, static_cast<float>(Style.Opacity)) : static_cast<float>(Style.Opacity);
		HudDragBorder->SetRenderOpacity(EffectiveOpacity);
	}

	const float ScaleF = FMath::Clamp(static_cast<float>(Style.Scale), 0.5f, 2.5f);
	const int32 OutlinePx = FMath::Clamp(Style.OutlineThickness, 0, 6);
	const int32 ScorePt = FMath::Clamp(FMath::RoundToInt(static_cast<float>(Style.ScoreFontSize) * ScaleF), 10, 96);
	const int32 ChainPt = FMath::Clamp(FMath::RoundToInt(static_cast<float>(Style.ChainFontSize) * ScaleF), 8, 64);
	const int32 BannerPt =
	    FMath::Clamp(FMath::RoundToInt(static_cast<float>(Style.ScoreFontSize) * 0.72f * ScaleF), 10, 72);
	const int32 SpeedPt =
	    FMath::Clamp(FMath::RoundToInt(static_cast<float>(Style.ChainFontSize) * 0.90f * ScaleF), 8, 56);

	if (LandmarkTextBlock.IsValid())
	{
		LandmarkTextBlock->SetFont(MakeOutlinedFont("Bold", BannerPt, OutlinePx));
	}
	if (PrimaryScoreTextBlock.IsValid())
	{
		PrimaryScoreTextBlock->SetFont(
		    MakeOutlinedFont("Bold", ScorePt, FMath::Max(OutlinePx, OutlinePx > 0 ? OutlinePx + 1 : 0)));
	}
	if (TrickChainTextBlock.IsValid())
	{
		TrickChainTextBlock->SetFont(MakeOutlinedFont("Bold", ChainPt, OutlinePx));
	}
	if (SpeedTextBlock.IsValid())
	{
		SpeedTextBlock->SetFont(MakeOutlinedFont("Bold", SpeedPt, OutlinePx));
	}
	const int32 BadgePt = FMath::Clamp(FMath::RoundToInt(13.0f * ScaleF), 8, 40);
	const int32 SwitchPt = FMath::Clamp(FMath::RoundToInt(15.0f * ScaleF), 10, 44);
	if (SwitchBadgeTextBlock.IsValid())
	{
		SwitchBadgeTextBlock->SetFont(MakeOutlinedFont("Bold", SwitchPt, OutlinePx));
	}
	if (RespawnHoldTextBlock.IsValid())
	{
		RespawnHoldTextBlock->SetFont(MakeOutlinedFont("Bold", BadgePt, OutlinePx));
	}
	if (GraceBarSizeBox.IsValid())
	{
		GraceBarSizeBox->SetWidthOverride(220.0f * ScaleF);
		GraceBarSizeBox->SetHeightOverride(FMath::Max(3.0f, 6.0f * ScaleF));
	}
	if (BalanceMeterBox.IsValid())
	{
		BalanceMeterBox->SetWidthOverride(220.0f * ScaleF);
		BalanceMeterBox->SetHeightOverride(FMath::Max(10.0f, 14.0f * ScaleF));
	}
}

void SCupSledTrickHUD::ReleaseDragCapture()
{
	bDragging = false;
	if (FSlateApplication::IsInitialized() &&
	    (HasMouseCaptureByUser(DragPointerUserIndex, static_cast<int32>(DragPointerIndex)) || HasMouseCapture()))
	{
		FSlateApplication::Get().ReleaseAllPointerCapture(DragPointerUserIndex);
		if (HasMouseCapture())
		{
			FSlateApplication::Get().ReleaseAllPointerCapture();
		}
	}
}

void SCupSledTrickHUD::Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime)
{
	SCompoundWidget::Tick(AllottedGeometry, InCurrentTime, InDeltaTime);

	const UCupSledSubsystem* Sub = OwnerSubsystem.Get();
	if (!IsValid(Sub))
	{
		ReleaseDragCapture();
		return;
	}

	const bool bCurDrag = Sub->IsHudDragEditMode();
	if (!bCurDrag && bDragging)
	{
		ReleaseDragCapture();
	}

	const uint32 Rev = Sub->GetHudStyleRevision();
	if (Rev != LastAppliedRevision || bCurDrag != bLastDragMode)
	{
		LastAppliedRevision = Rev;
		bLastDragMode = bCurDrag;
		ApplyStyle(Sub->GetActiveProfile().HudStyle, bCurDrag);
	}

	if (BalanceNeedleBorder.IsValid() && Sub->ShouldShowBalanceMeter())
	{
		const float ScaleF = FMath::Clamp(static_cast<float>(Sub->GetActiveProfile().HudStyle.Scale), 0.5f, 2.5f);
		const float OffsetX = Sub->GetBalanceMeterNorm() * (98.0f * ScaleF);
		BalanceNeedleBorder->SetRenderTransform(FSlateRenderTransform(FVector2D(OffsetX, 0.0f)));
	}
}

FReply SCupSledTrickHUD::OnMouseButtonDown(const FGeometry& /*MyGeometry*/, const FPointerEvent& MouseEvent)
{
	const UCupSledSubsystem* Sub = OwnerSubsystem.Get();
	if (!IsValid(Sub) || !Sub->IsHudDragEditMode())
	{
		return FReply::Unhandled();
	}
	if (MouseEvent.GetEffectingButton() == EKeys::LeftMouseButton)
	{
		bDragging = true;
		DragPointerUserIndex = MouseEvent.GetUserIndex();
		DragPointerIndex = MouseEvent.GetPointerIndex();
		DragLastScreenPos = MouseEvent.GetScreenSpacePosition();
		return FReply::Handled().CaptureMouse(SharedThis(this));
	}
	return FReply::Unhandled();
}

FReply SCupSledTrickHUD::OnMouseMove(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	if (!bDragging || !HasMouseCapture())
	{
		return FReply::Unhandled();
	}

	UCupSledSubsystem* Sub = OwnerSubsystem.Get();
	if (!IsValid(Sub) || !Sub->IsHudDragEditMode())
	{
		bDragging = false;
		return FReply::Handled().ReleaseMouseCapture();
	}

	const FVector2D CurPos = MouseEvent.GetScreenSpacePosition();
	const FVector2D ScreenDelta = CurPos - DragLastScreenPos;
	DragLastScreenPos = CurPos;

	const float GeoScale = FMath::Max(0.1f, MyGeometry.Scale);
	const FVector2D LocalDelta = ScreenDelta / GeoScale;

	auto& Hud = Sub->GetMutableProfile().HudStyle;
	Hud.OffsetX = FMath::Clamp(Hud.OffsetX + static_cast<double>(LocalDelta.X), -960.0, 960.0);
	Hud.OffsetY = FMath::Clamp(Hud.OffsetY + static_cast<double>(LocalDelta.Y), -540.0, 540.0);
	Sub->NotifyHudStyleModified();
	ApplyStyle(Hud, true);
	LastAppliedRevision = Sub->GetHudStyleRevision();
	return FReply::Handled();
}

FReply SCupSledTrickHUD::OnMouseButtonUp(const FGeometry& /*MyGeometry*/, const FPointerEvent& MouseEvent)
{
	if (bDragging && MouseEvent.GetEffectingButton() == EKeys::LeftMouseButton)
	{
		bDragging = false;
		return FReply::Handled().ReleaseMouseCapture();
	}
	return FReply::Unhandled();
}

void SCupSledTrickHUD::OnMouseCaptureLost(const FCaptureLostEvent& /*CaptureLostEvent*/)
{
	bDragging = false;
}

FCursorReply SCupSledTrickHUD::OnCursorQuery(const FGeometry& /*MyGeometry*/,
                                             const FPointerEvent& /*CursorEvent*/) const
{
	const UCupSledSubsystem* Sub = OwnerSubsystem.Get();
	if (IsValid(Sub) && Sub->IsHudDragEditMode())
	{
		return FCursorReply::Cursor(EMouseCursor::CardinalCross);
	}
	return FCursorReply::Unhandled();
}

EVisibility SCupSledTrickHUD::GetHUDRootVisibility() const
{
	const UCupSledSubsystem* Sub = OwnerSubsystem.Get();
	if (!IsValid(Sub) || !(Sub->ShouldShowTrickHUD() || Sub->ShouldShowControlsOverlay()))
	{
		return EVisibility::Collapsed;
	}
	return EVisibility::SelfHitTestInvisible;
}

EVisibility SCupSledTrickHUD::GetDragSurfaceVisibility() const
{
	const UCupSledSubsystem* Sub = OwnerSubsystem.Get();
	if (!IsValid(Sub) || !Sub->ShouldShowTrickHUD())
	{
		return EVisibility::Collapsed;
	}
	return Sub->IsHudDragEditMode() ? EVisibility::Visible : EVisibility::HitTestInvisible;
}

FSlateColor SCupSledTrickHUD::GetDragFrameColor() const
{
	const UCupSledSubsystem* Sub = OwnerSubsystem.Get();
	if (IsValid(Sub) && Sub->IsHudDragEditMode())
	{
		return FSlateColor(CupSled::UI::Srgb01ToLinear(0.98, 0.58, 0.14, 0.24f));
	}
	return FSlateColor(FLinearColor::Transparent);
}

FMargin SCupSledTrickHUD::GetDragFramePadding() const
{
	const UCupSledSubsystem* Sub = OwnerSubsystem.Get();
	if (IsValid(Sub) && Sub->IsHudDragEditMode())
	{
		return FMargin(6.0f, 4.0f);
	}
	return FMargin(0.0f);
}

FSlateColor SCupSledTrickHUD::GetCardBgColor() const
{
	const UCupSledSubsystem* Sub = OwnerSubsystem.Get();
	if (!IsValid(Sub))
	{
		return FSlateColor(FLinearColor::Transparent);
	}
	const auto& H = Sub->GetActiveProfile().HudStyle;
	if (H.BackgroundAlpha <= 0.01)
	{
		return FSlateColor(FLinearColor::Transparent);
	}
	return FSlateColor(CupSled::UI::Srgb01ToLinear(H.BackgroundColorRgb, static_cast<float>(H.BackgroundAlpha)));
}

FMargin SCupSledTrickHUD::GetCardPadding() const
{
	const UCupSledSubsystem* Sub = OwnerSubsystem.Get();
	if (!IsValid(Sub))
	{
		return FMargin(0.0f);
	}
	const auto& H = Sub->GetActiveProfile().HudStyle;
	return (H.BackgroundAlpha > 0.02) ? FMargin(14.0f, 8.0f) : FMargin(2.0f);
}

EVisibility SCupSledTrickHUD::GetDragHintVisibility() const
{
	const UCupSledSubsystem* Sub = OwnerSubsystem.Get();
	return (IsValid(Sub) && Sub->IsHudDragEditMode()) ? EVisibility::HitTestInvisible : EVisibility::Collapsed;
}

FText SCupSledTrickHUD::GetLandmarkBannerText() const
{
	const UCupSledSubsystem* Sub = OwnerSubsystem.Get();
	return IsValid(Sub) ? Sub->GetHUDLandmarkBannerText() : FText::GetEmpty();
}

EVisibility SCupSledTrickHUD::GetLandmarkBannerVisibility() const
{
	const UCupSledSubsystem* Sub = OwnerSubsystem.Get();
	if (!IsValid(Sub))
	{
		return EVisibility::Collapsed;
	}
	return Sub->GetHUDLandmarkBannerText().IsEmpty() ? EVisibility::Collapsed : EVisibility::HitTestInvisible;
}

FText SCupSledTrickHUD::GetPrimaryScoreText() const
{
	const UCupSledSubsystem* Sub = OwnerSubsystem.Get();
	return IsValid(Sub) ? Sub->GetHUDPrimaryText() : FText::GetEmpty();
}

EVisibility SCupSledTrickHUD::GetPrimaryScoreVisibility() const
{
	const UCupSledSubsystem* Sub = OwnerSubsystem.Get();
	if (!IsValid(Sub))
	{
		return EVisibility::Collapsed;
	}
	return Sub->GetHUDPrimaryText().IsEmpty() ? EVisibility::Collapsed : EVisibility::HitTestInvisible;
}

FSlateColor SCupSledTrickHUD::GetPrimaryScoreColor() const
{
	const UCupSledSubsystem* Sub = OwnerSubsystem.Get();
	return IsValid(Sub) ? Sub->GetHUDPrimaryColor() : FSlateColor(FLinearColor::White);
}

FText SCupSledTrickHUD::GetTrickChainText() const
{
	const UCupSledSubsystem* Sub = OwnerSubsystem.Get();
	return IsValid(Sub) ? Sub->GetHUDChainText() : FText::GetEmpty();
}

EVisibility SCupSledTrickHUD::GetTrickChainVisibility() const
{
	const UCupSledSubsystem* Sub = OwnerSubsystem.Get();
	if (!IsValid(Sub))
	{
		return EVisibility::Collapsed;
	}
	return Sub->GetHUDChainText().IsEmpty() ? EVisibility::Collapsed : EVisibility::HitTestInvisible;
}

FSlateColor SCupSledTrickHUD::GetChainColor() const
{
	const UCupSledSubsystem* Sub = OwnerSubsystem.Get();
	if (!IsValid(Sub))
	{
		return FSlateColor(FLinearColor::White);
	}
	return FSlateColor(CupSled::UI::Srgb01ToLinear(Sub->GetActiveProfile().HudStyle.ChainColorRgb));
}

FSlateColor SCupSledTrickHUD::GetAccentColor() const
{
	const UCupSledSubsystem* Sub = OwnerSubsystem.Get();
	if (!IsValid(Sub))
	{
		return FSlateColor(CupSled::UI::Srgb01ToLinear(1.0, 0.68, 0.16, 1.0f));
	}
	return FSlateColor(CupSled::UI::Srgb01ToLinear(Sub->GetActiveProfile().HudStyle.AccentColorRgb));
}

FText SCupSledTrickHUD::GetSpeedText() const
{
	const UCupSledSubsystem* Sub = OwnerSubsystem.Get();
	return IsValid(Sub) ? Sub->GetHUDSpeedText() : FText::GetEmpty();
}

EVisibility SCupSledTrickHUD::GetSpeedVisibility() const
{
	const UCupSledSubsystem* Sub = OwnerSubsystem.Get();
	if (!IsValid(Sub))
	{
		return EVisibility::Collapsed;
	}
	return Sub->GetHUDSpeedText().IsEmpty() ? EVisibility::Collapsed : EVisibility::HitTestInvisible;
}

TOptional<float> SCupSledTrickHUD::GetGraceBarPercent() const
{
	const UCupSledSubsystem* Sub = OwnerSubsystem.Get();
	return IsValid(Sub) ? TOptional<float>(Sub->GetHUDGraceFraction()) : TOptional<float>(0.0f);
}

EVisibility SCupSledTrickHUD::GetGraceBarVisibility() const
{
	const UCupSledSubsystem* Sub = OwnerSubsystem.Get();
	if (!IsValid(Sub))
	{
		return EVisibility::Collapsed;
	}
	return Sub->ShouldShowGraceBar() ? EVisibility::HitTestInvisible : EVisibility::Collapsed;
}

FText SCupSledTrickHUD::GetSwitchBadgeText() const
{
	const UCupSledSubsystem* Sub = OwnerSubsystem.Get();
	return IsValid(Sub) ? Sub->GetHUDSwitchText() : FText::GetEmpty();
}

EVisibility SCupSledTrickHUD::GetSwitchBadgeVisibility() const
{
	const UCupSledSubsystem* Sub = OwnerSubsystem.Get();
	if (!IsValid(Sub))
	{
		return EVisibility::Collapsed;
	}
	return Sub->ShouldShowSwitchBadge() ? EVisibility::HitTestInvisible : EVisibility::Collapsed;
}

FSlateColor SCupSledTrickHUD::GetSwitchBadgeColor() const
{
	const UCupSledSubsystem* Sub = OwnerSubsystem.Get();
	if (IsValid(Sub) && Sub->IsLocalRidingSwitchForBadge())
	{
		return FSlateColor(CupSled::UI::Srgb01ToLinear(0.22, 0.92, 1.0, 1.0f));
	}
	return FSlateColor(CupSled::UI::Srgb01ToLinear(0.95, 0.97, 1.0, 1.0f));
}

EVisibility SCupSledTrickHUD::GetControlsOverlayVisibility() const
{
	const UCupSledSubsystem* Sub = OwnerSubsystem.Get();
	if (!IsValid(Sub))
	{
		return EVisibility::Collapsed;
	}
	return Sub->ShouldShowControlsOverlay() ? EVisibility::HitTestInvisible : EVisibility::Collapsed;
}

FText SCupSledTrickHUD::GetControlsOverlayHeaderText() const
{
	const UCupSledSubsystem* Sub = OwnerSubsystem.Get();
	return IsValid(Sub) ? Sub->GetControlsOverlayHeaderText() : FText::GetEmpty();
}

FText SCupSledTrickHUD::GetControlsOverlayBodyText() const
{
	const UCupSledSubsystem* Sub = OwnerSubsystem.Get();
	return IsValid(Sub) ? Sub->GetControlsOverlayBodyText() : FText::GetEmpty();
}

FText SCupSledTrickHUD::GetRespawnHoldText() const
{
	const UCupSledSubsystem* Sub = OwnerSubsystem.Get();
	return IsValid(Sub) ? Sub->GetRespawnHoldText() : FText::GetEmpty();
}

EVisibility SCupSledTrickHUD::GetRespawnHoldVisibility() const
{
	const UCupSledSubsystem* Sub = OwnerSubsystem.Get();
	if (!IsValid(Sub))
	{
		return EVisibility::Collapsed;
	}
	return Sub->ShouldShowRespawnHoldIndicator() ? EVisibility::HitTestInvisible : EVisibility::Collapsed;
}

EVisibility SCupSledTrickHUD::GetBalanceMeterVisibility() const
{
	const UCupSledSubsystem* Sub = OwnerSubsystem.Get();
	if (!IsValid(Sub))
	{
		return EVisibility::Collapsed;
	}
	return Sub->ShouldShowBalanceMeter() ? EVisibility::HitTestInvisible : EVisibility::Collapsed;
}

FSlateColor SCupSledTrickHUD::GetBalanceNeedleColor() const
{
	const UCupSledSubsystem* Sub = OwnerSubsystem.Get();
	if (IsValid(Sub) && Sub->IsBalanceMeterWarning())
	{
		return FSlateColor(CupSled::UI::Srgb01ToLinear(1.0, 0.25, 0.18, 1.0f));
	}
	return FSlateColor(CupSled::UI::Srgb01ToLinear(1.0, 0.85, 0.22, 1.0f));
}
#endif
