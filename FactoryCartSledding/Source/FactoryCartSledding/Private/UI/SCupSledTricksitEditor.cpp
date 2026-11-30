#include "UI/SCupSledTricksitEditor.h"

#if !UE_SERVER
#include "Core/SledTricksitLandmark.h"
#include "CupSledSubsystem.h"
#include "Engine/CupSledTricksitCamBuildable.h"
#include "Engine/CupSledTricksitIcon.h"
#include "Input/Reply.h"
#include "InputCoreTypes.h"
#include "Styling/CoreStyle.h"
#include "UI/CupSledUiColors.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

namespace
{
struct FGapRoleChoice
{
	uint8 Value;
	const TCHAR* Label;
};

const FGapRoleChoice kGapRoleChoices[] = {{0, TEXT("Single Zone")}, {1, TEXT("Gap Start A")}, {2, TEXT("Gap End B")}};
} // namespace

void SCupSledTricksitEditor::Construct(const FArguments& InArgs)
{
	OwnerSubsystem = InArgs._Subsystem;
	TargetBuildable = InArgs._Target;

	FString InitName = TEXT("Tricksit Spot");
	int32 InitPts = 1000;
	float InitRadiusM = 8.0f;
	float InitCooldown = 6.0f;
	float InitVisibleDistM = 65.0f;
	FString InitGapTag;
	bDraftHiddenUntilDiscovered = false;

	if (const ACupSledTricksitCamBuildable* Cam = TargetBuildable.Get(); IsValid(Cam))
	{
		InitName = Cam->GetLandmarkName();
		InitPts = Cam->GetBonusPoints();
		SelectedCondition = Cam->GetConditionType();
		InitRadiusM = Cam->GetTriggerRadiusCm() / 100.0f;
		InitCooldown = Cam->GetCooldownSec();
		InitVisibleDistM = Cam->GetVisibleDistanceCm() / 100.0f;
		InitGapTag = Cam->GetGapPairTag();
		SelectedGapRole = Cam->GetGapRole();
		bDraftHiddenUntilDiscovered = Cam->GetHiddenUntilDiscovered();
	}

	DraftName = InitName;
	DraftBonusPoints = FString::FromInt(InitPts);
	DraftRadiusM = FString::SanitizeFloat(InitRadiusM);
	DraftCooldown = FString::SanitizeFloat(InitCooldown);
	DraftVisibleDistM = FString::SanitizeFloat(InitVisibleDistM);
	DraftGapTag = InitGapTag;

	const FSlateFontInfo HeaderFont = FCoreStyle::GetDefaultFontStyle("Bold", 18);
	const FSlateFontInfo LabelFont = FCoreStyle::GetDefaultFontStyle("Bold", 12);
	const FSlateFontInfo InputFont = FCoreStyle::GetDefaultFontStyle("Regular", 12);

	TSharedRef<SHorizontalBox> CondRow = SNew(SHorizontalBox);
	for (uint8 Val = 0; Val <= 5; ++Val)
	{
		CondRow->AddSlot()
		.AutoWidth()
		.Padding(FMargin(0.0f, 0.0f, 6.0f, 0.0f))
		[
			SNew(SButton)
			.ButtonColorAndOpacity(this, &SCupSledTricksitEditor::GetConditionButtonColor, Val)
			.OnClicked_Lambda([this, Val]()
			{
				SelectedCondition = Val;
				return FReply::Handled();
			})
			[
				SNew(STextBlock)
				.Font(LabelFont)
				.ColorAndOpacity(FLinearColor::White)
				.Text(FText::FromString(UTF8_TO_TCHAR(CupSled::Core::GetTricksitConditionLabel(Val))))
			]
		];
	}

	TSharedRef<SHorizontalBox> GapRoleRow = SNew(SHorizontalBox);
	for (const FGapRoleChoice& Choice : kGapRoleChoices)
	{
		const uint8 Val = Choice.Value;
		GapRoleRow->AddSlot()
		.AutoWidth()
		.Padding(FMargin(0.0f, 0.0f, 6.0f, 0.0f))
		[
			SNew(SButton)
			.ButtonColorAndOpacity(this, &SCupSledTricksitEditor::GetGapRoleButtonColor, Val)
			.OnClicked_Lambda([this, Val]()
			{
				SelectedGapRole = Val;
				return FReply::Handled();
			})
			[
				SNew(STextBlock)
				.Font(LabelFont)
				.ColorAndOpacity(FLinearColor::White)
				.Text(FText::FromString(Choice.Label))
			]
		];
	}

	ChildSlot
	[
		SNew(SBorder)
		.BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
		.BorderBackgroundColor(CupSled::UI::Srgb01ToLinear(0.0, 0.0, 0.0, 0.55f))
		.HAlign(HAlign_Center)
		.VAlign(VAlign_Center)
		[
			SNew(SBorder)
			.BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
			.BorderBackgroundColor(CupSled::UI::Srgb01ToLinear(0.05, 0.07, 0.10, 0.96f))
			.Padding(FMargin(22.0f))
			[
				SNew(SBox)
				.WidthOverride(640.0f)
				[
					SNew(SVerticalBox)

					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(FMargin(0.0f, 0.0f, 0.0f, 14.0f))
					[
						SNew(STextBlock)
						.Font(HeaderFont)
						.ColorAndOpacity(CupSled::UI::Srgb01ToLinear(1.0, 0.68, 0.16, 1.0f))
						.Text(INVTEXT("TRICKSIT CAM LANDMARK"))
					]

					// Landmark Name
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(FMargin(0.0f, 0.0f, 0.0f, 8.0f))
					[
						SNew(STextBlock)
						.Font(LabelFont)
						.ColorAndOpacity(FLinearColor::White)
						.Text(INVTEXT("Event / Obstacle Name (e.g. Factory Spaghetti Jump)"))
					]
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(FMargin(0.0f, 0.0f, 0.0f, 12.0f))
					[
						SAssignNew(NameBox, SEditableTextBox)
						.Font(InputFont)
						.ClearKeyboardFocusOnCommit(true)
						.RevertTextOnEscape(true)
						.Text(FText::FromString(DraftName))
						.OnTextChanged_Lambda([this](const FText& NewText)
						{
							DraftName = NewText.ToString();
						})
					]

					// Points + Radius + Cooldown
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(FMargin(0.0f, 0.0f, 0.0f, 12.0f))
					[
						SNew(SHorizontalBox)

						+ SHorizontalBox::Slot()
						.FillWidth(1.0f)
						.Padding(FMargin(0.0f, 0.0f, 10.0f, 0.0f))
						[
							SNew(SVerticalBox)
							+ SVerticalBox::Slot().AutoHeight()
							[
								SNew(STextBlock).Font(LabelFont).ColorAndOpacity(FLinearColor::White).Text(INVTEXT("Bonus Points"))
							]
							+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.0f, 4.0f, 0.0f, 0.0f))
							[
								SAssignNew(BonusPointsBox, SEditableTextBox)
								.Font(InputFont)
								.ClearKeyboardFocusOnCommit(true)
								.RevertTextOnEscape(true)
								.Text(FText::FromString(DraftBonusPoints))
								.OnTextChanged_Lambda([this](const FText& NewText)
								{
									DraftBonusPoints = NewText.ToString();
								})
							]
						]

						+ SHorizontalBox::Slot()
						.FillWidth(1.0f)
						.Padding(FMargin(0.0f, 0.0f, 10.0f, 0.0f))
						[
							SNew(SVerticalBox)
							+ SVerticalBox::Slot().AutoHeight()
							[
								SNew(STextBlock).Font(LabelFont).ColorAndOpacity(FLinearColor::White).Text(INVTEXT("Trigger Radius (m)"))
							]
							+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.0f, 4.0f, 0.0f, 0.0f))
							[
								SAssignNew(RadiusMetersBox, SEditableTextBox)
								.Font(InputFont)
								.ClearKeyboardFocusOnCommit(true)
								.RevertTextOnEscape(true)
								.Text(FText::FromString(DraftRadiusM))
								.OnTextChanged_Lambda([this](const FText& NewText)
								{
									DraftRadiusM = NewText.ToString();
								})
							]
						]

						+ SHorizontalBox::Slot()
						.FillWidth(1.0f)
						[
							SNew(SVerticalBox)
							+ SVerticalBox::Slot().AutoHeight()
							[
								SNew(STextBlock).Font(LabelFont).ColorAndOpacity(FLinearColor::White).Text(INVTEXT("Cooldown (sec)"))
							]
							+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.0f, 4.0f, 0.0f, 0.0f))
							[
								SAssignNew(CooldownBox, SEditableTextBox)
								.Font(InputFont)
								.ClearKeyboardFocusOnCommit(true)
								.RevertTextOnEscape(true)
								.Text(FText::FromString(DraftCooldown))
								.OnTextChanged_Lambda([this](const FText& NewText)
								{
									DraftCooldown = NewText.ToString();
								})
							]
						]
					]

					// Visibility Distance + Secret Easter Egg Option
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(FMargin(0.0f, 0.0f, 0.0f, 12.0f))
					[
						SNew(SHorizontalBox)

						+ SHorizontalBox::Slot()
						.FillWidth(1.0f)
						.Padding(FMargin(0.0f, 0.0f, 12.0f, 0.0f))
						[
							SNew(SVerticalBox)
							+ SVerticalBox::Slot().AutoHeight()
							[
								SNew(STextBlock).Font(LabelFont).ColorAndOpacity(FLinearColor::White).Text(INVTEXT("Marker Visible Range (m)"))
							]
							+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.0f, 4.0f, 0.0f, 0.0f))
							[
								SAssignNew(VisibleDistMetersBox, SEditableTextBox)
								.Font(InputFont)
								.ClearKeyboardFocusOnCommit(true)
								.RevertTextOnEscape(true)
								.Text(FText::FromString(DraftVisibleDistM))
								.OnTextChanged_Lambda([this](const FText& NewText)
								{
									DraftVisibleDistM = NewText.ToString();
								})
							]
						]

						+ SHorizontalBox::Slot()
						.FillWidth(1.2f)
						.VAlign(VAlign_Bottom)
						[
							SNew(SButton)
							.ContentPadding(FMargin(12.0f, 7.0f))
							.ButtonColorAndOpacity(this, &SCupSledTricksitEditor::GetHiddenToggleButtonColor)
							.OnClicked_Lambda([this]()
							{
								bDraftHiddenUntilDiscovered = !bDraftHiddenUntilDiscovered;
								return FReply::Handled();
							})
							[
								SNew(STextBlock)
								.Font(LabelFont)
								.ColorAndOpacity(FLinearColor::White)
								.Text_Lambda([this]() -> FText
								{
									return bDraftHiddenUntilDiscovered
										? INVTEXT("Hidden Easter Egg: ON (Secret)")
										: INVTEXT("Hidden Easter Egg: OFF");
								})
							]
						]
					]

					// Condition
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(FMargin(0.0f, 0.0f, 0.0f, 6.0f))
					[
						SNew(STextBlock)
						.Font(LabelFont)
						.ColorAndOpacity(FLinearColor::White)
						.Text(INVTEXT("Trigger Condition"))
					]
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(FMargin(0.0f, 0.0f, 0.0f, 12.0f))
					[
						CondRow
					]

					// Gap Role + Pair Tag (only shown when Jump Gap condition selected)
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(FMargin(0.0f, 0.0f, 0.0f, 12.0f))
					[
						SNew(SVerticalBox)
						.Visibility(this, &SCupSledTricksitEditor::GetGapTagVisibility)

						+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.0f, 0.0f, 0.0f, 6.0f))
						[
							SNew(STextBlock)
							.Font(LabelFont)
							.ColorAndOpacity(FLinearColor::White)
							.Text(INVTEXT("Jump Gap Role (optional A -> B pair)"))
						]
						+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.0f, 0.0f, 0.0f, 8.0f))
						[
							GapRoleRow
						]
						+ SVerticalBox::Slot().AutoHeight()
						[
							SNew(STextBlock)
							.Font(LabelFont)
							.ColorAndOpacity(FLinearColor::White)
							.Text(INVTEXT("Gap Pair Tag (must match between A and B)"))
						]
						+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.0f, 4.0f, 0.0f, 0.0f))
						[
							SAssignNew(GapTagBox, SEditableTextBox)
							.Font(InputFont)
							.ClearKeyboardFocusOnCommit(true)
							.RevertTextOnEscape(true)
							.Text(FText::FromString(DraftGapTag))
							.OnTextChanged_Lambda([this](const FText& NewText)
							{
								DraftGapTag = NewText.ToString();
							})
						]
					]

					// Action Buttons
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(FMargin(0.0f, 8.0f, 0.0f, 0.0f))
					[
						SNew(SHorizontalBox)

						+ SHorizontalBox::Slot().AutoWidth()
						[
							SNew(SButton)
							.ContentPadding(FMargin(14.0f, 6.0f))
							.ButtonColorAndOpacity(CupSled::UI::Srgb01ToLinear(0.66, 0.14, 0.14, 1.0f))
							.OnClicked(this, &SCupSledTricksitEditor::HandleDeleteClicked)
							[
								SNew(STextBlock).Font(LabelFont).ColorAndOpacity(FLinearColor::White).Text(INVTEXT("Delete Landmark"))
							]
						]

						+ SHorizontalBox::Slot().FillWidth(1.0f) [ SNew(SBox) ]

						+ SHorizontalBox::Slot().AutoWidth().Padding(FMargin(0.0f, 0.0f, 10.0f, 0.0f))
						[
							SNew(SButton)
							.ContentPadding(FMargin(16.0f, 6.0f))
							.ButtonColorAndOpacity(CupSled::UI::Srgb01ToLinear(0.22, 0.25, 0.30, 1.0f))
							.OnClicked(this, &SCupSledTricksitEditor::HandleCancelClicked)
							[
								SNew(STextBlock).Font(LabelFont).ColorAndOpacity(FLinearColor::White).Text(INVTEXT("Cancel"))
							]
						]

						+ SHorizontalBox::Slot().AutoWidth()
						[
							SNew(SButton)
							.ContentPadding(FMargin(18.0f, 6.0f))
							.ButtonColorAndOpacity(CupSled::UI::Srgb01ToLinear(0.95, 0.56, 0.14, 1.0f))
							.OnClicked(this, &SCupSledTricksitEditor::HandleSaveClicked)
							[
								SNew(STextBlock).Font(LabelFont).ColorAndOpacity(FLinearColor::Black).Text(INVTEXT("Save Landmark"))
							]
						]
					]
				]
			]
		]
	];
}

FReply SCupSledTricksitEditor::OnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent)
{
	if (InKeyEvent.GetKey() == EKeys::Escape)
	{
		return HandleCancelClicked();
	}
	return SCompoundWidget::OnKeyDown(MyGeometry, InKeyEvent);
}

FReply SCupSledTricksitEditor::HandleSaveClicked()
{
	UCupSledSubsystem* Sub = OwnerSubsystem.Get();
	ACupSledTricksitCamBuildable* Cam = TargetBuildable.Get();
	if (IsValid(Sub))
	{
		if (IsValid(Cam) && !Cam->IsActorBeingDestroyed())
		{
			const FString Name = DraftName.TrimStartAndEnd();
			const int32 Pts = FMath::Clamp(FCString::Atoi(*DraftBonusPoints), 0, 1000000);
			const float RawRadM = FCString::Atof(*DraftRadiusM);
			const float SafeRadM = (FMath::IsFinite(RawRadM) && RawRadM > 0.0f) ? RawRadM : 8.0f;
			const float RadCm = FMath::Clamp(SafeRadM * 100.0f, 150.0f, 5000.0f);
			const float RawCd = FCString::Atof(*DraftCooldown);
			const float SafeCd = (FMath::IsFinite(RawCd) && RawCd > 0.0f) ? RawCd : 6.0f;
			const float Cd = FMath::Clamp(SafeCd, 0.5f, 60.0f);
			const float RawVisM = FCString::Atof(*DraftVisibleDistM);
			const float SafeVisM = (FMath::IsFinite(RawVisM) && RawVisM > 0.0f) ? RawVisM : 65.0f;
			const float VisCm = FMath::Clamp(SafeVisM * 100.0f, 500.0f, 50000.0f);
			const FString GapTag = DraftGapTag.TrimStartAndEnd();

			Sub->SubmitTricksitCamEdit(Cam, Name.IsEmpty() ? TEXT("Tricksit Spot") : Name, Pts, SelectedCondition,
			                           RadCm, Cd, GapTag, SelectedGapRole, VisCm, bDraftHiddenUntilDiscovered);
		}
		Sub->CloseTricksitEditor();
	}
	return FReply::Handled();
}

FReply SCupSledTricksitEditor::HandleDeleteClicked()
{
	UCupSledSubsystem* Sub = OwnerSubsystem.Get();
	ACupSledTricksitCamBuildable* Cam = TargetBuildable.Get();
	if (IsValid(Sub))
	{
		if (IsValid(Cam))
		{
			Sub->DismantleTricksitCam(Cam);
		}
		Sub->CloseTricksitEditor();
	}
	return FReply::Handled();
}

FReply SCupSledTricksitEditor::HandleCancelClicked()
{
	if (UCupSledSubsystem* Sub = OwnerSubsystem.Get(); IsValid(Sub))
	{
		Sub->CloseTricksitEditor();
	}
	return FReply::Handled();
}

FSlateColor SCupSledTricksitEditor::GetConditionButtonColor(uint8 ConditionIdx) const
{
	return (SelectedCondition == ConditionIdx) ? FSlateColor(CupSled::UI::Srgb01ToLinear(0.95, 0.56, 0.14, 1.0f))
	                                           : FSlateColor(CupSled::UI::Srgb01ToLinear(0.18, 0.22, 0.28, 1.0f));
}

FSlateColor SCupSledTricksitEditor::GetGapRoleButtonColor(uint8 RoleIdx) const
{
	return (SelectedGapRole == RoleIdx) ? FSlateColor(CupSled::UI::Srgb01ToLinear(0.20, 0.72, 0.90, 1.0f))
	                                    : FSlateColor(CupSled::UI::Srgb01ToLinear(0.18, 0.22, 0.28, 1.0f));
}

FSlateColor SCupSledTricksitEditor::GetHiddenToggleButtonColor() const
{
	return bDraftHiddenUntilDiscovered ? FSlateColor(CupSled::UI::Srgb01ToLinear(0.68, 0.24, 0.88, 1.0f))
	                                   : FSlateColor(CupSled::UI::Srgb01ToLinear(0.18, 0.22, 0.28, 1.0f));
}

EVisibility SCupSledTricksitEditor::GetGapTagVisibility() const
{
	return (SelectedCondition == static_cast<uint8>(CupSled::Core::ETricksitCondition::JumpGap))
	           ? EVisibility::Visible
	           : EVisibility::Collapsed;
}
#endif
