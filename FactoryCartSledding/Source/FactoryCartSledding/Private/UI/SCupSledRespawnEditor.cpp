#include "UI/SCupSledRespawnEditor.h"

#if !UE_SERVER
#include "CupSledSubsystem.h"
#include "Engine/CupSledRespawnPointBuildable.h"
#include "Input/Reply.h"
#include "InputCoreTypes.h"
#include "Styling/CoreStyle.h"
#include "UI/CupSledUiColors.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

void SCupSledRespawnEditor::Construct(const FArguments& InArgs)
{
	OwnerSubsystem = InArgs._Subsystem;
	TargetPoint = InArgs._Target;

	FString InitName = TEXT("Respawn Point");
	int32 InitOrder = 1;
	float InitVisDistM = 90.0f;
	bDraftIsSummitStart = false;

	if (const ACupSledRespawnPointBuildable* Pt = TargetPoint.Get(); IsValid(Pt))
	{
		InitName = Pt->GetPointName();
		InitOrder = Pt->GetOrderIndex();
		InitVisDistM = Pt->GetVisibleDistanceCm() / 100.0f;
		bDraftIsSummitStart = Pt->GetIsSummitStart();
	}

	DraftPointName = InitName;
	DraftOrderIndex = FString::FromInt(InitOrder);
	DraftVisibleDistM = FString::SanitizeFloat(InitVisDistM);

	const FSlateFontInfo HeaderFont = FCoreStyle::GetDefaultFontStyle("Bold", 18);
	const FSlateFontInfo LabelFont = FCoreStyle::GetDefaultFontStyle("Bold", 12);
	const FSlateFontInfo InputFont = FCoreStyle::GetDefaultFontStyle("Regular", 12);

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
				.WidthOverride(560.0f)
				[
					SNew(SVerticalBox)

					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(FMargin(0.0f, 0.0f, 0.0f, 14.0f))
					[
						SNew(STextBlock)
						.Font(HeaderFont)
						.ColorAndOpacity(CupSled::UI::Srgb01ToLinear(0.32, 0.90, 1.0, 1.0f))
						.Text(INVTEXT("SLED RESPAWN POINT"))
					]

					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(FMargin(0.0f, 0.0f, 0.0f, 6.0f))
					[
						SNew(STextBlock)
						.Font(LabelFont)
						.ColorAndOpacity(FLinearColor::White)
						.Text(INVTEXT("Checkpoint / Summit Name (e.g. Summit Peak, Canyon Drop)"))
					]
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(FMargin(0.0f, 0.0f, 0.0f, 12.0f))
					[
						SAssignNew(NameBox, SEditableTextBox)
						.Font(InputFont)
						.ClearKeyboardFocusOnCommit(true)
						.RevertTextOnEscape(true)
						.Text(FText::FromString(DraftPointName))
						.OnTextChanged_Lambda([this](const FText& NewText)
						{
							DraftPointName = NewText.ToString();
						})
					]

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
								SNew(STextBlock).Font(LabelFont).ColorAndOpacity(FLinearColor::White).Text(INVTEXT("Course Order # (Lower = Higher)"))
							]
							+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.0f, 4.0f, 0.0f, 0.0f))
							[
								SAssignNew(OrderIndexBox, SEditableTextBox)
								.Font(InputFont)
								.ClearKeyboardFocusOnCommit(true)
								.RevertTextOnEscape(true)
								.Text(FText::FromString(DraftOrderIndex))
								.OnTextChanged_Lambda([this](const FText& NewText)
								{
									DraftOrderIndex = NewText.ToString();
								})
							]
						]

						+ SHorizontalBox::Slot()
						.FillWidth(1.0f)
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
					]

					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(FMargin(0.0f, 0.0f, 0.0f, 16.0f))
					[
						SNew(SButton)
						.ContentPadding(FMargin(14.0f, 8.0f))
						.ButtonColorAndOpacity(this, &SCupSledRespawnEditor::GetSummitToggleButtonColor)
						.OnClicked_Lambda([this]()
						{
							bDraftIsSummitStart = !bDraftIsSummitStart;
							return FReply::Handled();
						})
						[
							SNew(STextBlock)
							.Font(LabelFont)
							.ColorAndOpacity(FLinearColor::White)
							.Text_Lambda([this]() -> FText
							{
								return bDraftIsSummitStart
									? INVTEXT("Summit / Top Start Point: ON (Hold [E] / /top target)")
									: INVTEXT("Summit / Top Start Point: OFF (Normal Checkpoint)");
							})
						]
					]

					+ SVerticalBox::Slot()
					.AutoHeight()
					[
						SNew(SHorizontalBox)

						+ SHorizontalBox::Slot().AutoWidth()
						[
							SNew(SButton)
							.ContentPadding(FMargin(14.0f, 6.0f))
							.ButtonColorAndOpacity(CupSled::UI::Srgb01ToLinear(0.66, 0.14, 0.14, 1.0f))
							.OnClicked(this, &SCupSledRespawnEditor::HandleDeleteClicked)
							[
								SNew(STextBlock).Font(LabelFont).ColorAndOpacity(FLinearColor::White).Text(INVTEXT("Delete Point"))
							]
						]

						+ SHorizontalBox::Slot().FillWidth(1.0f) [ SNew(SBox) ]

						+ SHorizontalBox::Slot().AutoWidth().Padding(FMargin(0.0f, 0.0f, 10.0f, 0.0f))
						[
							SNew(SButton)
							.ContentPadding(FMargin(16.0f, 6.0f))
							.ButtonColorAndOpacity(CupSled::UI::Srgb01ToLinear(0.22, 0.25, 0.30, 1.0f))
							.OnClicked(this, &SCupSledRespawnEditor::HandleCancelClicked)
							[
								SNew(STextBlock).Font(LabelFont).ColorAndOpacity(FLinearColor::White).Text(INVTEXT("Cancel"))
							]
						]

						+ SHorizontalBox::Slot().AutoWidth()
						[
							SNew(SButton)
							.ContentPadding(FMargin(18.0f, 6.0f))
							.ButtonColorAndOpacity(CupSled::UI::Srgb01ToLinear(0.32, 0.88, 0.98, 1.0f))
							.OnClicked(this, &SCupSledRespawnEditor::HandleSaveClicked)
							[
								SNew(STextBlock).Font(LabelFont).ColorAndOpacity(FLinearColor::Black).Text(INVTEXT("Save Respawn"))
							]
						]
					]
				]
			]
		]
	];
}

FReply SCupSledRespawnEditor::OnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent)
{
	if (InKeyEvent.GetKey() == EKeys::Escape)
	{
		return HandleCancelClicked();
	}
	return SCompoundWidget::OnKeyDown(MyGeometry, InKeyEvent);
}

FReply SCupSledRespawnEditor::HandleSaveClicked()
{
	UCupSledSubsystem* Sub = OwnerSubsystem.Get();
	ACupSledRespawnPointBuildable* Pt = TargetPoint.Get();
	if (IsValid(Sub))
	{
		if (IsValid(Pt) && !Pt->IsActorBeingDestroyed())
		{
			const FString Name = DraftPointName.TrimStartAndEnd();
			const int32 OrderIdx = FMath::Clamp(FCString::Atoi(*DraftOrderIndex), 0, 999);
			const float RawVisM = FCString::Atof(*DraftVisibleDistM);
			const float SafeVisM = (FMath::IsFinite(RawVisM) && RawVisM > 0.0f) ? RawVisM : 90.0f;
			const float VisCm = FMath::Clamp(SafeVisM * 100.0f, 500.0f, 50000.0f);

			Sub->SubmitRespawnPointEdit(Pt, Name.IsEmpty() ? TEXT("Respawn Point") : Name, OrderIdx,
			                            bDraftIsSummitStart, VisCm);
		}
		Sub->CloseRespawnEditor();
	}
	return FReply::Handled();
}

FReply SCupSledRespawnEditor::HandleDeleteClicked()
{
	UCupSledSubsystem* Sub = OwnerSubsystem.Get();
	ACupSledRespawnPointBuildable* Pt = TargetPoint.Get();
	if (IsValid(Sub))
	{
		if (IsValid(Pt))
		{
			Sub->DismantleRespawnPoint(Pt);
		}
		Sub->CloseRespawnEditor();
	}
	return FReply::Handled();
}

FReply SCupSledRespawnEditor::HandleCancelClicked()
{
	if (UCupSledSubsystem* Sub = OwnerSubsystem.Get(); IsValid(Sub))
	{
		Sub->CloseRespawnEditor();
	}
	return FReply::Handled();
}

FSlateColor SCupSledRespawnEditor::GetSummitToggleButtonColor() const
{
	return bDraftIsSummitStart ? FSlateColor(CupSled::UI::Srgb01ToLinear(0.95, 0.56, 0.14, 1.0f))
	                           : FSlateColor(CupSled::UI::Srgb01ToLinear(0.18, 0.22, 0.28, 1.0f));
}
#endif
