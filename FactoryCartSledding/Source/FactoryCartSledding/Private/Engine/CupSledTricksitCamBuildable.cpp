#include "Engine/CupSledTricksitCamBuildable.h"

#include "Components/SceneComponent.h"
#include "Components/SphereComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Core/SledTricksitLandmark.h"
#include "CupSledLog.h"
#include "CupSledSubsystem.h"
#include "Engine/CupSledChatCommands.h"
#include "Engine/CupSledRespawnPointBuildable.h"
#include "Engine/CupSledTricksitIcon.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "FGBuildCategory.h"
#include "FGCharacterPlayer.h"
#include "FGSchematicCategory.h"
#include "FGSchematicManager.h"
#include "Net/UnrealNetwork.h"
#include "UObject/ConstructorHelpers.h"
#include "UObject/SoftObjectPath.h"

namespace
{
// Verified in SML/Config/DefaultEngine.ini: BuildGun = ECC_GameTraceChannel5, Interact = ECC_GameTraceChannel13.
constexpr ECollisionChannel kBuildGunTraceChannel = ECC_GameTraceChannel5;
constexpr ECollisionChannel kInteractTraceChannel = ECC_GameTraceChannel13;
} // namespace

#if !UE_SERVER
#include "Camera/PlayerCameraManager.h"
#include "Components/WidgetComponent.h"
#include "GameFramework/PlayerController.h"
#include "Styling/CoreStyle.h"
#include "Styling/SlateBrush.h"
#include "UI/CupSledUiColors.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/Text/STextBlock.h"

namespace
{
class SCupSledTricksitMarkerWidget : public SCompoundWidget
{
  public:
	SLATE_BEGIN_ARGS(SCupSledTricksitMarkerWidget)
	{
	}
	SLATE_ARGUMENT(TWeakObjectPtr<const ACupSledTricksitCamBuildable>, Owner)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs)
	{
		OwnerCam = InArgs._Owner;
		SetVisibility(EVisibility::HitTestInvisible);

		if (UTexture2D* Tex = CupSledTricksitIcon::GetOrCreateIconTexture(); IsValid(Tex))
		{
			IconBrush.SetResourceObject(Tex);
			IconBrush.ImageSize = FVector2D(104.0f, 104.0f);
		}
		else
		{
			IconBrush = *FCoreStyle::Get().GetBrush("WhiteBrush");
			IconBrush.ImageSize = FVector2D(84.0f, 84.0f);
		}

		FSlateFontInfo TitleFont = FCoreStyle::GetDefaultFontStyle("Bold", 15);
		TitleFont.OutlineSettings = FFontOutlineSettings(2, FLinearColor::Black);

		FSlateFontInfo SubFont = FCoreStyle::GetDefaultFontStyle("Bold", 11);
		SubFont.OutlineSettings = FFontOutlineSettings(2, FLinearColor::Black);

		FSlateFontInfo ActionFont = FCoreStyle::GetDefaultFontStyle("Bold", 12);
		ActionFont.OutlineSettings = FFontOutlineSettings(2, FLinearColor::Black);

		ChildSlot
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot()
			.AutoHeight()
			.HAlign(HAlign_Center)
			[
				SNew(SImage)
				.Image(&IconBrush)
			]
			+ SVerticalBox::Slot()
			.AutoHeight()
			.HAlign(HAlign_Center)
			.Padding(FMargin(0.0f, 3.0f, 0.0f, 0.0f))
			[
				SNew(STextBlock)
				.Font(TitleFont)
				.ColorAndOpacity_Lambda([this]() -> FSlateColor
				{
					if (const ACupSledTricksitCamBuildable* Cam = OwnerCam.Get(); IsValid(Cam) && Cam->GetIsLookedAtForDismantle())
					{
						return FSlateColor(CupSled::UI::Srgb01ToLinear(1.0, 0.30, 0.25, 1.0f));
					}
					return FSlateColor(CupSled::UI::Srgb01ToLinear(1.0, 0.74, 0.24, 1.0f));
				})
				.Justification(ETextJustify::Center)
				.Text_Lambda([this]() -> FText
				{
					if (const ACupSledTricksitCamBuildable* Cam = OwnerCam.Get(); IsValid(Cam))
					{
						const FString Prefix = (Cam->GetHiddenUntilDiscovered() && !Cam->IsDiscoveredLocally())
							? TEXT("[HIDDEN] ")
							: TEXT("");
						return FText::Format(
							INVTEXT("{0}{1} (+{2})"),
							FText::FromString(Prefix),
							FText::FromString(Cam->GetLandmarkName()),
							FText::AsNumber(Cam->GetBonusPoints()));
					}
					return FText::GetEmpty();
				})
			]
			+ SVerticalBox::Slot()
			.AutoHeight()
			.HAlign(HAlign_Center)
			.Padding(FMargin(0.0f, 1.0f, 0.0f, 0.0f))
			[
				SNew(STextBlock)
				.Font(SubFont)
				.ColorAndOpacity(CupSled::UI::Srgb01ToLinear(0.86, 0.92, 0.98, 0.96f))
				.Justification(ETextJustify::Center)
				.Text_Lambda([this]() -> FText
				{
					if (const ACupSledTricksitCamBuildable* Cam = OwnerCam.Get(); IsValid(Cam))
					{
						const float RadiusM = Cam->GetTriggerRadiusCm() / 100.0f;
						if (Cam->GetConditionType() == 4 && Cam->GetGapRole() != 0)
						{
							const TCHAR* RoleStr = (Cam->GetGapRole() == 1) ? TEXT("Start A") : TEXT("End B");
							return FText::FromString(FString::Printf(
								TEXT("Gap %s (%s) • %.1fm"),
								RoleStr,
								*Cam->GetGapPairTag(),
								RadiusM));
						}
						return FText::FromString(FString::Printf(
							TEXT("%s • %.1fm"),
							UTF8_TO_TCHAR(CupSled::Core::GetTricksitConditionLabel(Cam->GetConditionType())),
							RadiusM));
					}
					return FText::GetEmpty();
				})
			]
			+ SVerticalBox::Slot()
			.AutoHeight()
			.HAlign(HAlign_Center)
			.Padding(FMargin(0.0f, 2.0f, 0.0f, 0.0f))
			[
				SNew(STextBlock)
				.Font(ActionFont)
				.Justification(ETextJustify::Center)
				.Visibility_Lambda([this]() -> EVisibility
				{
					const ACupSledTricksitCamBuildable* Cam = OwnerCam.Get();
					return (IsValid(Cam) && (Cam->GetIsLookedAtForDismantle() || Cam->GetIsLookedAtForUse()))
						? EVisibility::Visible
						: EVisibility::Collapsed;
				})
				.ColorAndOpacity_Lambda([this]() -> FSlateColor
				{
					if (const ACupSledTricksitCamBuildable* Cam = OwnerCam.Get(); IsValid(Cam) && Cam->GetIsLookedAtForDismantle())
					{
						return FSlateColor(CupSled::UI::Srgb01ToLinear(1.0, 0.30, 0.25, 1.0f));
					}
					return FSlateColor(CupSled::UI::Srgb01ToLinear(0.28, 0.88, 1.0, 1.0f));
				})
				.Text_Lambda([this]() -> FText
				{
					if (const ACupSledTricksitCamBuildable* Cam = OwnerCam.Get(); IsValid(Cam))
					{
						if (Cam->GetIsLookedAtForDismantle())
						{
							return INVTEXT("[Click] DISMANTLE LANDMARK");
						}
						if (Cam->GetIsLookedAtForUse())
						{
							if (const UWorld* W = Cam->GetWorld(); IsValid(W))
							{
								if (const UCupSledSubsystem* Sub = W->GetSubsystem<UCupSledSubsystem>();
									IsValid(Sub) && Sub->IsDevMenuUnlocked())
								{
									return INVTEXT("[E] EDIT / DELETE LANDMARK");
								}
							}
						}
					}
					return FText::GetEmpty();
				})
			]
		];
	}

  private:
	TWeakObjectPtr<const ACupSledTricksitCamBuildable> OwnerCam;
	FSlateBrush IconBrush;
};
} // namespace
#endif

// ============================================================================
// Hologram
// ============================================================================

ACupSledTricksitCamHologram::ACupSledTricksitCamHologram()
{
	mNeedsValidFloor = false;
	mCanNudgeHologram = true;
}

void ACupSledTricksitCamHologram::SetHologramLocationAndRotation(const FHitResult& hitResult)
{
	FVector TargetLoc;
	if (hitResult.bBlockingHit)
	{
		TargetLoc = hitResult.ImpactPoint + FVector(0.0, 0.0, 120.0);
	}
	else
	{
		const FVector Dir = (hitResult.TraceEnd - hitResult.TraceStart).GetSafeNormal();
		TargetLoc = hitResult.TraceStart + (Dir.IsNearlyZero() ? FVector::ForwardVector : Dir) * 600.0;
	}

	SetActorLocationAndRotation(TargetLoc, FRotator(0.0, static_cast<double>(mScrollRotation), 0.0));
}

// ============================================================================
// Buildable
// ============================================================================

ACupSledTricksitCamBuildable::ACupSledTricksitCamBuildable(const FObjectInitializer& ObjectInitializer)
    : Super(ObjectInitializer)
{
	bReplicates = true;
	bAlwaysRelevant = true;
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = true;

	mDisplayName = INVTEXT("Tricksit Cam");
	mDescription = INVTEXT("Floating landmark beacon awarding bonus combo points for trick events.");
	mHologramClass = ACupSledTricksitCamHologram::StaticClass();
	mSkipBuildEffect = true;
	mCanContainLightweightInstances = false;

	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	SetRootComponent(SceneRoot);

	InteractSphere = CreateDefaultSubobject<USphereComponent>(TEXT("InteractSphere"));
	InteractSphere->SetupAttachment(SceneRoot);
	InteractSphere->InitSphereRadius(110.0f);
	InteractSphere->SetGenerateOverlapEvents(false);
	InteractSphere->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	InteractSphere->SetCollisionObjectType(ECC_WorldDynamic);
	InteractSphere->SetCollisionResponseToAllChannels(ECR_Ignore);
	InteractSphere->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
	InteractSphere->SetCollisionResponseToChannel(kBuildGunTraceChannel, ECR_Block);
	InteractSphere->SetCollisionResponseToChannel(kInteractTraceChannel, ECR_Block);

	SilhouetteMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("SilhouetteMesh"));
	SilhouetteMesh->SetupAttachment(SceneRoot);
	SilhouetteMesh->SetRelativeScale3D(FVector(1.3f, 0.9f, 0.9f));
	SilhouetteMesh->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	SilhouetteMesh->SetCollisionObjectType(ECC_WorldDynamic);
	SilhouetteMesh->SetCollisionResponseToAllChannels(ECR_Ignore);
	SilhouetteMesh->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
	SilhouetteMesh->SetCollisionResponseToChannel(kBuildGunTraceChannel, ECR_Block);
	SilhouetteMesh->SetCollisionResponseToChannel(kInteractTraceChannel, ECR_Block);
	SilhouetteMesh->SetCastShadow(false);

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeFinder(TEXT("/Engine/BasicShapes/Cube.Cube"));
	if (CubeFinder.Succeeded())
	{
		SilhouetteMesh->SetStaticMesh(CubeFinder.Object);
	}
}

void ACupSledTricksitCamBuildable::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ACupSledTricksitCamBuildable, LandmarkName);
	DOREPLIFETIME(ACupSledTricksitCamBuildable, BonusPoints);
	DOREPLIFETIME(ACupSledTricksitCamBuildable, ConditionType);
	DOREPLIFETIME(ACupSledTricksitCamBuildable, TriggerRadiusCm);
	DOREPLIFETIME(ACupSledTricksitCamBuildable, CooldownSec);
	DOREPLIFETIME(ACupSledTricksitCamBuildable, GapPairTag);
	DOREPLIFETIME(ACupSledTricksitCamBuildable, GapRole);
	DOREPLIFETIME(ACupSledTricksitCamBuildable, VisibleDistanceCm);
	DOREPLIFETIME(ACupSledTricksitCamBuildable, bHiddenUntilDiscovered);
}

void ACupSledTricksitCamBuildable::BeginPlay()
{
	Super::BeginPlay();

	if (GetBuiltWithRecipe() == nullptr)
	{
		SetBuiltWithRecipe(UCupSledTricksitCamRecipe::StaticClass());
	}

	if (IsRunningDedicatedServer())
	{
		SetActorTickEnabled(false);
	}

#if !UE_SERVER
	if (!IsRunningDedicatedServer() && !IsValid(RuntimeMarkerComponent))
	{
		if (IsValid(SilhouetteMesh))
		{
			SilhouetteMesh->SetHiddenInGame(true);
		}
		UWidgetComponent* WidgetComp = NewObject<UWidgetComponent>(this, TEXT("TricksitFloatingIcon"), RF_Transient);
		if (IsValid(WidgetComp))
		{
			WidgetComp->SetupAttachment(SceneRoot);
			WidgetComp->SetWidgetSpace(EWidgetSpace::Screen);
			WidgetComp->SetDrawAtDesiredSize(true);
			WidgetComp->SetPivot(FVector2D(0.5f, 0.5f));
			WidgetComp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			WidgetComp->SetSlateWidget(SNew(SCupSledTricksitMarkerWidget).Owner(this));
			WidgetComp->RegisterComponent();
			RuntimeMarkerComponent = WidgetComp;
		}
	}
#endif
}

void ACupSledTricksitCamBuildable::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

#if !UE_SERVER
	if (IsValid(RuntimeMarkerComponent))
	{
		bool bShouldShow = !GetIsDismantled();
		if (bShouldShow && !bIsLookedAtForUse && !bIsLookedAtForDismantle)
		{
			const UWorld* World = GetWorld();
			const UCupSledSubsystem* Sub = IsValid(World) ? World->GetSubsystem<UCupSledSubsystem>() : nullptr;
			const bool bRevealAll = IsValid(Sub) && Sub->IsRevealHiddenSpotsEnabled();
			if (bHiddenUntilDiscovered && !bDiscoveredLocally && !bRevealAll)
			{
				bShouldShow = false;
			}
			else
			{
				const APlayerController* PC = IsValid(World) ? World->GetFirstPlayerController() : nullptr;
				const APawn* ViewPawn = IsValid(PC) ? PC->GetPawn() : nullptr;
				const FVector RefLoc = IsValid(ViewPawn) ? ViewPawn->GetActorLocation()
				                                         : (IsValid(PC) && IsValid(PC->PlayerCameraManager)
				                                                ? PC->PlayerCameraManager->GetCameraLocation()
				                                                : GetActorLocation());
				const double MaxDistCm = FMath::Max(300.0, static_cast<double>(VisibleDistanceCm));
				bShouldShow = (FVector::DistSquared(RefLoc, GetActorLocation()) <= MaxDistCm * MaxDistCm);
			}
		}
		if (RuntimeMarkerComponent->IsVisible() != bShouldShow)
		{
			RuntimeMarkerComponent->SetVisibility(bShouldShow, true);
		}
		if (bShouldShow)
		{
			const double BobZ = FMath::Sin(GetGameTimeSinceCreation() * 2.2) * 12.0;
			RuntimeMarkerComponent->SetRelativeLocation(FVector(0.0, 0.0, HoverBaseZ + BobZ));
		}
	}
#endif
}

void ACupSledTricksitCamBuildable::UpdateUseState_Implementation(AFGCharacterPlayer* /*byCharacter*/,
                                                                 const FVector& /*atLocation*/,
                                                                 UPrimitiveComponent* /*componentHit*/,
                                                                 FUseState& out_useState)
{
	if (GetIsDismantled() || IsActorBeingDestroyed())
	{
		return;
	}
	out_useState.SetUseState(UFGUseState_Valid::StaticClass());
}

void ACupSledTricksitCamBuildable::OnUse_Implementation(AFGCharacterPlayer* byCharacter, const FUseState& /*state*/)
{
	if (!IsValid(byCharacter) || !byCharacter->IsLocallyControlled())
	{
		return;
	}
	if (UWorld* World = GetWorld(); IsValid(World))
	{
		if (UCupSledSubsystem* Sub = World->GetSubsystem<UCupSledSubsystem>(); IsValid(Sub))
		{
			Sub->OpenTricksitEditor(this);
		}
	}
}

void ACupSledTricksitCamBuildable::StartIsLookedAt_Implementation(AFGCharacterPlayer* byCharacter,
                                                                  const FUseState& state)
{
	Super::StartIsLookedAt_Implementation(byCharacter, state);
	bIsLookedAtForUse = true;
}

void ACupSledTricksitCamBuildable::StopIsLookedAt_Implementation(AFGCharacterPlayer* byCharacter,
                                                                 const FUseState& state)
{
	bIsLookedAtForUse = false;
	Super::StopIsLookedAt_Implementation(byCharacter, state);
}

FText ACupSledTricksitCamBuildable::GetLookAtDecription_Implementation(AFGCharacterPlayer* /*byCharacter*/,
                                                                       const FUseState& /*state*/) const
{
	bool bDevUnlocked = false;
	if (const UWorld* W = GetWorld(); IsValid(W))
	{
		if (const UCupSledSubsystem* Sub = W->GetSubsystem<UCupSledSubsystem>(); IsValid(Sub))
		{
			bDevUnlocked = Sub->IsDevMenuUnlocked();
		}
	}
	return FText::Format(bDevUnlocked ? INVTEXT("Press [E] to edit Tricksit Cam: {0} (+{1}, {2}m)")
	                                  : INVTEXT("Tricksit Spot: {0} (+{1}, {2}m)"),
	                     FText::FromString(LandmarkName), FText::AsNumber(BonusPoints),
	                     FText::AsNumber(FMath::RoundToInt(TriggerRadiusCm / 100.0f)));
}

void ACupSledTricksitCamBuildable::Dismantle_Implementation()
{
	bIsLookedAtForUse = false;
	bIsLookedAtForDismantle = false;
#if !UE_SERVER
	if (IsValid(RuntimeMarkerComponent))
	{
		RuntimeMarkerComponent->SetVisibility(false, true);
	}
#endif
	if (UWorld* World = GetWorld(); IsValid(World))
	{
		if (UCupSledSubsystem* Sub = World->GetSubsystem<UCupSledSubsystem>(); IsValid(Sub))
		{
			Sub->CloseTricksitEditorIfTarget(this);
		}
	}
	Super::Dismantle_Implementation();
	if (HasAuthority() && !IsActorBeingDestroyed())
	{
		SetLifeSpan(0.35f);
	}
}

void ACupSledTricksitCamBuildable::StartIsLookedAtForDismantle_Implementation(AFGCharacterPlayer* byCharacter)
{
	Super::StartIsLookedAtForDismantle_Implementation(byCharacter);
	bIsLookedAtForDismantle = true;
}

void ACupSledTricksitCamBuildable::StopIsLookedAtForDismantle_Implementation(AFGCharacterPlayer* byCharacter)
{
	bIsLookedAtForDismantle = false;
	Super::StopIsLookedAtForDismantle_Implementation(byCharacter);
}

FText ACupSledTricksitCamBuildable::GetDismantleDisplayName_Implementation(AFGCharacterPlayer* /*byCharacter*/) const
{
	return FText::Format(INVTEXT("Tricksit Cam: {0}"), FText::FromString(LandmarkName));
}

void ACupSledTricksitCamBuildable::DismantleOnAuthority()
{
	if (!HasAuthority() || IsActorBeingDestroyed() || GetIsDismantled())
	{
		return;
	}
	IFGDismantleInterface::Execute_Dismantle(this);
}

void ACupSledTricksitCamBuildable::OnRep_LandmarkConfig()
{
	// Slate marker text reads LandmarkName & BonusPoints live via TAttribute/lambda.
}

void ACupSledTricksitCamBuildable::ApplyLandmarkConfigOnAuthority(const FString& InName, int32 InBonusPoints,
                                                                  uint8 InConditionType, float InRadiusCm,
                                                                  float InCooldownSec, const FString& InGapPairTag,
                                                                  uint8 InGapRole, float InVisibleDistanceCm,
                                                                  bool bInHiddenUntilDiscovered)
{
	if (!HasAuthority() || IsActorBeingDestroyed() || GetIsDismantled())
	{
		return;
	}

	const FString TrimmedName = InName.TrimStartAndEnd();
	LandmarkName = TrimmedName.IsEmpty() ? TEXT("Tricksit Spot") : TrimmedName.Left(64);
	BonusPoints = FMath::Clamp(InBonusPoints, 0, 1000000);
	ConditionType = FMath::Min<uint8>(InConditionType, 5);
	TriggerRadiusCm = FMath::Clamp(InRadiusCm, 150.0f, 5000.0f);
	CooldownSec = FMath::Clamp(InCooldownSec, 0.5f, 60.0f);
	GapPairTag = InGapPairTag.TrimStartAndEnd().Left(48);
	GapRole = FMath::Min<uint8>(InGapRole, 2);
	VisibleDistanceCm = FMath::Clamp(InVisibleDistanceCm, 500.0f, 50000.0f);
	bHiddenUntilDiscovered = bInHiddenUntilDiscovered;
	ForceNetUpdate();
}

// ============================================================================
// Descriptor / Recipe / Unlock / Schematic / SML WorldModule
// ============================================================================

UCupSledTricksitCamDescriptor::UCupSledTricksitCamDescriptor()
{
	mUseDisplayNameAndDescription = true;
	mDisplayName = INVTEXT("Tricksit Cam");
	mDescription = INVTEXT(
	    "Floating landmark marker for Tricksit Cam bonus trick events. Place in the air or near rails/pipes/beams and press [E] to customize.");
	mBuildableClass = ACupSledTricksitCamBuildable::StaticClass();
	mStackSize = EStackSize::SS_ONE;
	mCanBeDiscarded = true;
	mMenuPriority = 999.0f;
}

void UCupSledTricksitCamDescriptor::ConfigureDefaults(UTexture2D* IconTex, TSubclassOf<UFGCategory> Category,
                                                      TSubclassOf<UFGCategory> SubCategory)
{
	if (Category)
	{
		mCategory = Category;
	}
	if (SubCategory)
	{
		mSubCategories.Reset();
		mSubCategories.Add(SubCategory);
	}
	if (IsValid(IconTex))
	{
		mSmallIcon = IconTex;
		mPersistentBigIcon = IconTex;
	}
}

UCupSledTricksitCamRecipe::UCupSledTricksitCamRecipe()
{
	mDisplayNameOverride = true;
	mDisplayName = INVTEXT("Tricksit Cam");
	mManufactoringDuration = 1.0f;
	mManualManufacturingMultiplier = 1.0f;
	mManufacturingMenuPriority = 999.0f;
	mProduct.Add(FItemAmount(UCupSledTricksitCamDescriptor::StaticClass(), 1));
	mProducedIn.Add(TSoftClassPtr<UObject>(
	    FSoftObjectPath(TEXT("/Game/FactoryGame/Equipment/BuildGun/BP_BuildGun.BP_BuildGun_C"))));
}

UCupSledTricksitCamUnlock::UCupSledTricksitCamUnlock()
{
	mRecipes.Add(UCupSledTricksitCamRecipe::StaticClass());
}

UCupSledTricksitCamSchematic::UCupSledTricksitCamSchematic()
{
	mType = ESchematicType::EST_Custom;
	mDisplayName = INVTEXT("Tricksit Cam Landmarks");
	mDescription = INVTEXT("Unlocks the floating Tricksit Cam beacon for custom trick landmarks.");
	mTechTier = 0;
	mMenuPriority = 999.0f;
	mTimeToComplete = 0.0f;
	mDependenciesBlocksSchematicAccess = false;
	mHiddenUntilDependenciesMet = false;
	if (UCupSledTricksitCamUnlock* Unlock =
	        CreateDefaultSubobject<UCupSledTricksitCamUnlock>(TEXT("TricksitCamUnlock")))
	{
		mUnlocks.Add(Unlock);
	}
}

void UCupSledTricksitCamSchematic::ConfigureCategoryAndIcon(TSubclassOf<UFGSchematicCategory> Category,
                                                            UTexture2D* IconTex)
{
	if (Category)
	{
		mSchematicCategory = Category;
	}
	if (IsValid(IconTex))
	{
		mSmallSchematicIcon = IconTex;
		mSchematicIcon.SetResourceObject(IconTex);
		mSchematicIcon.ImageSize = FVector2D(128.0f, 128.0f);
	}
}

UCupSledGameWorldModule::UCupSledGameWorldModule()
{
	bRootModule = true;
	mSchematics.Add(UCupSledTricksitCamSchematic::StaticClass());
	mSchematics.Add(UCupSledRespawnPointSchematic::StaticClass());
	mChatCommands.Add(ACupSledTopChatCommand::StaticClass());
	mChatCommands.Add(ACupSledRespawnChatCommand::StaticClass());
}

void UCupSledGameWorldModule::DispatchLifecycleEvent(ELifecyclePhase Phase)
{
	if (Phase == ELifecyclePhase::CONSTRUCTION)
	{
		if (UClass* TreeSchematic =
		        LoadClass<UFGSchematic>(nullptr, TEXT("/FactoryCartSledding/FCS_Schematic.FCS_Schematic_C")))
		{
			mSchematics.AddUnique(TreeSchematic);
		}

		UTexture2D* IconTex = CupSledTricksitIcon::GetOrCreateIconTexture();
		TSubclassOf<UFGCategory> OrgCat = LoadClass<UFGCategory>(
		    nullptr,
		    TEXT("/Game/FactoryGame/Interface/UI/InGame/BuildMenu/BuildCategories/BC_Organization.BC_Organization_C"));
		TSubclassOf<UFGCategory> SignsSubCat = LoadClass<UFGCategory>(
		    nullptr,
		    TEXT(
		        "/Game/FactoryGame/Interface/UI/InGame/BuildMenu/BuildCategories/Sub_Organisation/SC_Signs.SC_Signs_C"));
		TSubclassOf<UFGSchematicCategory> SchemOrgCat = LoadClass<UFGSchematicCategory>(
		    nullptr, TEXT("/Game/FactoryGame/Schematics/SchematicCategories/SC_Organisation.SC_Organisation_C"));

		if (UCupSledTricksitCamDescriptor* DescCDO = GetMutableDefault<UCupSledTricksitCamDescriptor>())
		{
			DescCDO->ConfigureDefaults(IconTex, OrgCat, SignsSubCat);
		}
		if (UCupSledTricksitCamSchematic* SchemCDO = GetMutableDefault<UCupSledTricksitCamSchematic>())
		{
			SchemCDO->ConfigureCategoryAndIcon(SchemOrgCat, IconTex);
		}
		if (UCupSledRespawnPointDescriptor* RespawnDescCDO = GetMutableDefault<UCupSledRespawnPointDescriptor>())
		{
			RespawnDescCDO->ConfigureDefaults(IconTex, OrgCat, SignsSubCat);
		}
		if (UCupSledRespawnPointSchematic* RespawnSchemCDO = GetMutableDefault<UCupSledRespawnPointSchematic>())
		{
			RespawnSchemCDO->ConfigureCategoryAndIcon(SchemOrgCat, IconTex);
		}
	}

	Super::DispatchLifecycleEvent(Phase);

	if (Phase == ELifecyclePhase::POST_INITIALIZATION)
	{
		if (UWorld* World = GetWorld(); IsValid(World) && World->GetNetMode() != NM_Client)
		{
			if (AFGSchematicManager* SchemMgr = AFGSchematicManager::Get(World); IsValid(SchemMgr))
			{
				for (const TSubclassOf<UFGSchematic>& Schematic : mSchematics)
				{
					if (!SchemMgr->IsSchematicPurchased(Schematic))
					{
						SchemMgr->GiveAccessToSchematic(Schematic, nullptr, ESchematicUnlockFlags::None);
					}
				}
			}
		}
	}
}
