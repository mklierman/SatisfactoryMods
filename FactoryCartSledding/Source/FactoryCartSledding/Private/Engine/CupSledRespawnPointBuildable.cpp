#include "Engine/CupSledRespawnPointBuildable.h"

#include "Components/SceneComponent.h"
#include "Components/SphereComponent.h"
#include "Components/StaticMeshComponent.h"
#include "CupSledLog.h"
#include "CupSledSubsystem.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "FGBuildCategory.h"
#include "FGCharacterPlayer.h"
#include "FGSchematicCategory.h"
#include "GameFramework/PlayerController.h"
#include "Net/UnrealNetwork.h"
#include "UObject/ConstructorHelpers.h"
#include "UObject/SoftObjectPath.h"

namespace
{
constexpr ECollisionChannel kRespawnBuildGunChannel = ECC_GameTraceChannel5;
constexpr ECollisionChannel kRespawnInteractChannel = ECC_GameTraceChannel13;
} // namespace

#if !UE_SERVER
#include "Camera/PlayerCameraManager.h"
#include "Components/WidgetComponent.h"
#include "Styling/CoreStyle.h"
#include "UI/CupSledUiColors.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/Text/STextBlock.h"

namespace
{
class SCupSledRespawnMarkerWidget : public SCompoundWidget
{
  public:
	SLATE_BEGIN_ARGS(SCupSledRespawnMarkerWidget)
	{
	}
	SLATE_ARGUMENT(TWeakObjectPtr<const ACupSledRespawnPointBuildable>, Owner)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs)
	{
		OwnerPoint = InArgs._Owner;
		SetVisibility(EVisibility::HitTestInvisible);

		FSlateFontInfo BadgeFont = FCoreStyle::GetDefaultFontStyle("Bold", 11);
		BadgeFont.OutlineSettings = FFontOutlineSettings(2, FLinearColor::Black);

		FSlateFontInfo TitleFont = FCoreStyle::GetDefaultFontStyle("Bold", 15);
		TitleFont.OutlineSettings = FFontOutlineSettings(2, FLinearColor::Black);

		FSlateFontInfo ActionFont = FCoreStyle::GetDefaultFontStyle("Bold", 12);
		ActionFont.OutlineSettings = FFontOutlineSettings(2, FLinearColor::Black);

		ChildSlot
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot()
			.AutoHeight()
			.HAlign(HAlign_Center)
			[
				SNew(STextBlock)
				.Font(BadgeFont)
				.ColorAndOpacity_Lambda([this]() -> FSlateColor
				{
					if (const ACupSledRespawnPointBuildable* Pt = OwnerPoint.Get(); IsValid(Pt) && Pt->GetIsSummitStart())
					{
						return FSlateColor(CupSled::UI::Srgb01ToLinear(1.0, 0.84, 0.24, 1.0f));
					}
					return FSlateColor(CupSled::UI::Srgb01ToLinear(0.32, 0.90, 1.0, 0.95f));
				})
				.Justification(ETextJustify::Center)
				.Text_Lambda([this]() -> FText
				{
					if (const ACupSledRespawnPointBuildable* Pt = OwnerPoint.Get(); IsValid(Pt))
					{
						if (Pt->GetIsSummitStart())
						{
							return INVTEXT("[SUMMIT START]");
						}
						return FText::FromString(FString::Printf(TEXT("CHECKPOINT #%d"), Pt->GetOrderIndex()));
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
				.Font(TitleFont)
				.ColorAndOpacity_Lambda([this]() -> FSlateColor
				{
					if (const ACupSledRespawnPointBuildable* Pt = OwnerPoint.Get(); IsValid(Pt) && Pt->GetIsLookedAtForDismantle())
					{
						return FSlateColor(CupSled::UI::Srgb01ToLinear(1.0, 0.30, 0.25, 1.0f));
					}
					return FSlateColor(CupSled::UI::Srgb01ToLinear(0.95, 0.98, 1.0, 1.0f));
				})
				.Justification(ETextJustify::Center)
				.Text_Lambda([this]() -> FText
				{
					if (const ACupSledRespawnPointBuildable* Pt = OwnerPoint.Get(); IsValid(Pt))
					{
						return FText::FromString(Pt->GetPointName());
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
					const ACupSledRespawnPointBuildable* Pt = OwnerPoint.Get();
					return (IsValid(Pt) && (Pt->GetIsLookedAtForDismantle() || Pt->GetIsLookedAtForUse()))
						? EVisibility::Visible
						: EVisibility::Collapsed;
				})
				.ColorAndOpacity_Lambda([this]() -> FSlateColor
				{
					if (const ACupSledRespawnPointBuildable* Pt = OwnerPoint.Get(); IsValid(Pt) && Pt->GetIsLookedAtForDismantle())
					{
						return FSlateColor(CupSled::UI::Srgb01ToLinear(1.0, 0.30, 0.25, 1.0f));
					}
					return FSlateColor(CupSled::UI::Srgb01ToLinear(0.28, 0.88, 1.0, 1.0f));
				})
				.Text_Lambda([this]() -> FText
				{
					if (const ACupSledRespawnPointBuildable* Pt = OwnerPoint.Get(); IsValid(Pt))
					{
						if (Pt->GetIsLookedAtForDismantle())
						{
							return INVTEXT("[Click] DISMANTLE RESPAWN POINT");
						}
						if (Pt->GetIsLookedAtForUse())
						{
							if (const UWorld* W = Pt->GetWorld(); IsValid(W))
							{
								if (const UCupSledSubsystem* Sub = W->GetSubsystem<UCupSledSubsystem>();
									IsValid(Sub) && Sub->IsDevMenuUnlocked())
								{
									return INVTEXT("[E] EDIT / DELETE RESPAWN POINT");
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
	TWeakObjectPtr<const ACupSledRespawnPointBuildable> OwnerPoint;
};
} // namespace
#endif

// ============================================================================
// Hologram
// ============================================================================

ACupSledRespawnPointHologram::ACupSledRespawnPointHologram()
{
	mNeedsValidFloor = false;
	mCanNudgeHologram = true;
}

void ACupSledRespawnPointHologram::SetHologramLocationAndRotation(const FHitResult& hitResult)
{
	FVector TargetLoc;
	if (hitResult.bBlockingHit)
	{
		TargetLoc = hitResult.ImpactPoint + FVector(0.0, 0.0, 28.0);
	}
	else
	{
		const FVector Dir = (hitResult.TraceEnd - hitResult.TraceStart).GetSafeNormal();
		TargetLoc = hitResult.TraceStart + (Dir.IsNearlyZero() ? FVector::ForwardVector : Dir) * 550.0;
	}

	SetActorLocationAndRotation(TargetLoc, FRotator(0.0, static_cast<double>(mScrollRotation), 0.0));
}

// ============================================================================
// Buildable
// ============================================================================

ACupSledRespawnPointBuildable::ACupSledRespawnPointBuildable(const FObjectInitializer& ObjectInitializer)
    : Super(ObjectInitializer)
{
	bReplicates = true;
	bAlwaysRelevant = true;
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = true;

	mDisplayName = INVTEXT("Sled Respawn Point");
	mDescription = INVTEXT(
	    "Directional checkpoint and Summit Start beacon. Tap [E] while sledding to warp to the last checkpoint; hold [E] or use /top to warp to the Summit.");
	mHologramClass = ACupSledRespawnPointHologram::StaticClass();
	mSkipBuildEffect = true;
	mCanContainLightweightInstances = false;

	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	SetRootComponent(SceneRoot);

	InteractSphere = CreateDefaultSubobject<USphereComponent>(TEXT("InteractSphere"));
	InteractSphere->SetupAttachment(SceneRoot);
	InteractSphere->InitSphereRadius(95.0f);
	InteractSphere->SetGenerateOverlapEvents(false);
	InteractSphere->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	InteractSphere->SetCollisionObjectType(ECC_WorldDynamic);
	InteractSphere->SetCollisionResponseToAllChannels(ECR_Ignore);
	InteractSphere->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
	InteractSphere->SetCollisionResponseToChannel(kRespawnBuildGunChannel, ECR_Block);
	InteractSphere->SetCollisionResponseToChannel(kRespawnInteractChannel, ECR_Block);

	SilhouetteMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("SilhouetteMesh"));
	SilhouetteMesh->SetupAttachment(SceneRoot);
	SilhouetteMesh->SetRelativeScale3D(FVector(1.1f, 1.1f, 0.25f));
	SilhouetteMesh->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	SilhouetteMesh->SetCollisionObjectType(ECC_WorldDynamic);
	SilhouetteMesh->SetCollisionResponseToAllChannels(ECR_Ignore);
	SilhouetteMesh->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
	SilhouetteMesh->SetCollisionResponseToChannel(kRespawnBuildGunChannel, ECR_Block);
	SilhouetteMesh->SetCollisionResponseToChannel(kRespawnInteractChannel, ECR_Block);
	SilhouetteMesh->SetCastShadow(false);

	ArrowShaftMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("ArrowShaftMesh"));
	ArrowShaftMesh->SetupAttachment(SceneRoot);
	ArrowShaftMesh->SetRelativeLocation(FVector(35.0, 0.0, 8.0));
	ArrowShaftMesh->SetRelativeScale3D(FVector(0.95f, 0.16f, 0.08f));
	ArrowShaftMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	ArrowShaftMesh->SetCollisionResponseToAllChannels(ECR_Ignore);
	ArrowShaftMesh->SetGenerateOverlapEvents(false);
	ArrowShaftMesh->SetCastShadow(false);

	ArrowHeadMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("ArrowHeadMesh"));
	ArrowHeadMesh->SetupAttachment(SceneRoot);
	ArrowHeadMesh->SetRelativeLocation(FVector(96.0, 0.0, 8.0));
	ArrowHeadMesh->SetRelativeRotation(FRotator(-90.0, 0.0, 0.0));
	ArrowHeadMesh->SetRelativeScale3D(FVector(0.42f, 0.42f, 0.45f));
	ArrowHeadMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	ArrowHeadMesh->SetCollisionResponseToAllChannels(ECR_Ignore);
	ArrowHeadMesh->SetGenerateOverlapEvents(false);
	ArrowHeadMesh->SetCastShadow(false);

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeFinder(TEXT("/Engine/BasicShapes/Cube.Cube"));
	if (CubeFinder.Succeeded())
	{
		SilhouetteMesh->SetStaticMesh(CubeFinder.Object);
		ArrowShaftMesh->SetStaticMesh(CubeFinder.Object);
	}
	static ConstructorHelpers::FObjectFinder<UStaticMesh> ConeFinder(TEXT("/Engine/BasicShapes/Cone.Cone"));
	if (ConeFinder.Succeeded())
	{
		ArrowHeadMesh->SetStaticMesh(ConeFinder.Object);
	}
}

void ACupSledRespawnPointBuildable::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ACupSledRespawnPointBuildable, PointName);
	DOREPLIFETIME(ACupSledRespawnPointBuildable, OrderIndex);
	DOREPLIFETIME(ACupSledRespawnPointBuildable, bIsSummitStart);
	DOREPLIFETIME(ACupSledRespawnPointBuildable, VisibleDistanceCm);
}

void ACupSledRespawnPointBuildable::BeginPlay()
{
	Super::BeginPlay();

	if (GetBuiltWithRecipe() == nullptr)
	{
		SetBuiltWithRecipe(UCupSledRespawnPointRecipe::StaticClass());
	}

	if (IsRunningDedicatedServer())
	{
		SetActorTickEnabled(false);
	}

#if !UE_SERVER
	if (!IsRunningDedicatedServer() && !IsValid(RuntimeMarkerComponent))
	{
		UWidgetComponent* WidgetComp = NewObject<UWidgetComponent>(this, TEXT("RespawnFloatingMarker"), RF_Transient);
		if (IsValid(WidgetComp))
		{
			WidgetComp->SetupAttachment(SceneRoot);
			WidgetComp->SetRelativeLocation(FVector(0.0, 0.0, 95.0));
			WidgetComp->SetWidgetSpace(EWidgetSpace::Screen);
			WidgetComp->SetDrawAtDesiredSize(true);
			WidgetComp->SetPivot(FVector2D(0.5f, 0.5f));
			WidgetComp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			WidgetComp->SetSlateWidget(SNew(SCupSledRespawnMarkerWidget).Owner(this));
			WidgetComp->RegisterComponent();
			RuntimeMarkerComponent = WidgetComp;
		}
	}
#endif
}

void ACupSledRespawnPointBuildable::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

#if !UE_SERVER
	if (IsValid(RuntimeMarkerComponent))
	{
		bool bShouldShow = !GetIsDismantled();
		if (bShouldShow && !bIsLookedAtForUse && !bIsLookedAtForDismantle)
		{
			const UWorld* World = GetWorld();
			const APlayerController* PC = IsValid(World) ? World->GetFirstPlayerController() : nullptr;
			const APawn* ViewPawn = IsValid(PC) ? PC->GetPawn() : nullptr;
			const FVector RefLoc = IsValid(ViewPawn) ? ViewPawn->GetActorLocation()
			                                         : (IsValid(PC) && IsValid(PC->PlayerCameraManager)
			                                                ? PC->PlayerCameraManager->GetCameraLocation()
			                                                : GetActorLocation());
			const double MaxDistCm = FMath::Max(300.0, static_cast<double>(VisibleDistanceCm));
			bShouldShow = (FVector::DistSquared(RefLoc, GetActorLocation()) <= MaxDistCm * MaxDistCm);
		}
		if (RuntimeMarkerComponent->IsVisible() != bShouldShow)
		{
			RuntimeMarkerComponent->SetVisibility(bShouldShow, true);
		}
	}
#endif
}

void ACupSledRespawnPointBuildable::UpdateUseState_Implementation(AFGCharacterPlayer* /*byCharacter*/,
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

void ACupSledRespawnPointBuildable::OnUse_Implementation(AFGCharacterPlayer* byCharacter, const FUseState& /*state*/)
{
	if (!IsValid(byCharacter) || !byCharacter->IsLocallyControlled())
	{
		return;
	}
	if (UWorld* World = GetWorld(); IsValid(World))
	{
		if (UCupSledSubsystem* Sub = World->GetSubsystem<UCupSledSubsystem>(); IsValid(Sub))
		{
			Sub->OpenRespawnEditor(this);
		}
	}
}

void ACupSledRespawnPointBuildable::StartIsLookedAt_Implementation(AFGCharacterPlayer* byCharacter,
                                                                   const FUseState& state)
{
	Super::StartIsLookedAt_Implementation(byCharacter, state);
	bIsLookedAtForUse = true;
}

void ACupSledRespawnPointBuildable::StopIsLookedAt_Implementation(AFGCharacterPlayer* byCharacter,
                                                                  const FUseState& state)
{
	bIsLookedAtForUse = false;
	Super::StopIsLookedAt_Implementation(byCharacter, state);
}

FText ACupSledRespawnPointBuildable::GetLookAtDecription_Implementation(AFGCharacterPlayer* /*byCharacter*/,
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
	return FText::Format(bDevUnlocked ? INVTEXT("Press [E] to edit Respawn Point: {0} (#{1}{2})")
	                                  : INVTEXT("Respawn Point: {0} (#{1}{2})"),
	                     FText::FromString(PointName), FText::AsNumber(OrderIndex),
	                     bIsSummitStart ? INVTEXT(", Summit") : FText::GetEmpty());
}

void ACupSledRespawnPointBuildable::Dismantle_Implementation()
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
			Sub->CloseRespawnEditorIfTarget(this);
		}
	}
	Super::Dismantle_Implementation();
	if (HasAuthority() && !IsActorBeingDestroyed())
	{
		SetLifeSpan(0.35f);
	}
}

void ACupSledRespawnPointBuildable::StartIsLookedAtForDismantle_Implementation(AFGCharacterPlayer* byCharacter)
{
	Super::StartIsLookedAtForDismantle_Implementation(byCharacter);
	bIsLookedAtForDismantle = true;
}

void ACupSledRespawnPointBuildable::StopIsLookedAtForDismantle_Implementation(AFGCharacterPlayer* byCharacter)
{
	bIsLookedAtForDismantle = false;
	Super::StopIsLookedAtForDismantle_Implementation(byCharacter);
}

FText ACupSledRespawnPointBuildable::GetDismantleDisplayName_Implementation(AFGCharacterPlayer* /*byCharacter*/) const
{
	return FText::Format(INVTEXT("Respawn Point: {0}"), FText::FromString(PointName));
}

void ACupSledRespawnPointBuildable::DismantleOnAuthority()
{
	if (!HasAuthority() || IsActorBeingDestroyed() || GetIsDismantled())
	{
		return;
	}
	IFGDismantleInterface::Execute_Dismantle(this);
}

void ACupSledRespawnPointBuildable::OnRep_PointConfig()
{
	// Slate marker reads replicated fields live via lambda.
}

void ACupSledRespawnPointBuildable::ApplyRespawnConfigOnAuthority(const FString& InPointName, int32 InOrderIndex,
                                                                  bool bInIsSummitStart, float InVisibleDistanceCm)
{
	if (!HasAuthority() || IsActorBeingDestroyed() || GetIsDismantled())
	{
		return;
	}

	const FString Trimmed = InPointName.TrimStartAndEnd();
	PointName = Trimmed.IsEmpty() ? TEXT("Respawn Point") : Trimmed.Left(64);
	OrderIndex = FMath::Clamp(InOrderIndex, 0, 999);
	bIsSummitStart = bInIsSummitStart;
	VisibleDistanceCm = FMath::Clamp(InVisibleDistanceCm, 500.0f, 50000.0f);
	ForceNetUpdate();
}

FVector ACupSledRespawnPointBuildable::GetRespawnSpawnLocation() const
{
	return GetActorLocation() + FVector(0.0, 0.0, 58.0);
}

FRotator ACupSledRespawnPointBuildable::GetRespawnSpawnRotation() const
{
	return FRotator(0.0, GetActorRotation().Yaw, 0.0);
}

// ============================================================================
// Descriptor / Recipe / Unlock / Schematic
// ============================================================================

UCupSledRespawnPointDescriptor::UCupSledRespawnPointDescriptor()
{
	mUseDisplayNameAndDescription = true;
	mDisplayName = INVTEXT("Sled Respawn Point");
	mDescription = INVTEXT(
	    "Place along mountain runs facing downhill. Passing near sets your checkpoint; tap [E] while sledding to warp here, hold [E] or type /top to warp to the Summit Start.");
	mBuildableClass = ACupSledRespawnPointBuildable::StaticClass();
	mStackSize = EStackSize::SS_ONE;
	mCanBeDiscarded = true;
	mMenuPriority = 1000.0f;
}

void UCupSledRespawnPointDescriptor::ConfigureDefaults(UTexture2D* IconTex, TSubclassOf<UFGCategory> Category,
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

UCupSledRespawnPointRecipe::UCupSledRespawnPointRecipe()
{
	mDisplayNameOverride = true;
	mDisplayName = INVTEXT("Sled Respawn Point");
	mManufactoringDuration = 1.0f;
	mManualManufacturingMultiplier = 1.0f;
	mManufacturingMenuPriority = 1000.0f;
	mProduct.Add(FItemAmount(UCupSledRespawnPointDescriptor::StaticClass(), 1));
	mProducedIn.Add(TSoftClassPtr<UObject>(
	    FSoftObjectPath(TEXT("/Game/FactoryGame/Equipment/BuildGun/BP_BuildGun.BP_BuildGun_C"))));
}

UCupSledRespawnPointUnlock::UCupSledRespawnPointUnlock()
{
	mRecipes.Add(UCupSledRespawnPointRecipe::StaticClass());
}

UCupSledRespawnPointSchematic::UCupSledRespawnPointSchematic()
{
	mType = ESchematicType::EST_Custom;
	mDisplayName = INVTEXT("Sled Respawn Points");
	mDescription = INVTEXT("Unlocks the Sled Respawn Point checkpoint / summit start beacon for custom mountain runs.");
	mTechTier = 0;
	mMenuPriority = 1000.0f;
	mTimeToComplete = 0.0f;
	mDependenciesBlocksSchematicAccess = false;
	mHiddenUntilDependenciesMet = false;
	if (UCupSledRespawnPointUnlock* Unlock =
	        CreateDefaultSubobject<UCupSledRespawnPointUnlock>(TEXT("RespawnPointUnlock")))
	{
		mUnlocks.Add(Unlock);
	}
}

void UCupSledRespawnPointSchematic::ConfigureCategoryAndIcon(TSubclassOf<UFGSchematicCategory> Category,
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
