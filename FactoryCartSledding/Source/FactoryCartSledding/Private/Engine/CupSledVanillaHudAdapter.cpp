#include "Engine/CupSledVanillaHudAdapter.h"

#if !UE_SERVER
#include "Blueprint/UserWidget.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Widget.h"
#include "FGHUD.h"
#include "FGPlayerController.h"
#include "UI/FGButtonHintBar.h"
#include "UI/FGGameUI.h"

namespace
{
bool IsExcludedHudContainerName(const FString& Name)
{
	return Name.Contains(TEXT("MenuSlot"), ESearchCase::IgnoreCase) ||
	       Name.Contains(TEXT("PauseMenu"), ESearchCase::IgnoreCase) ||
	       Name.Contains(TEXT("InteractPanel"), ESearchCase::IgnoreCase) ||
	       Name.Contains(TEXT("ChatWindow"), ESearchCase::IgnoreCase) ||
	       Name.Contains(TEXT("PopupModal"), ESearchCase::IgnoreCase);
}
} // namespace

void FCupSledVanillaHudAdapter::CollectWidgetsRecursive(UUserWidget* UserWidget, int32 Depth,
                                                        TArray<UWidget*>& OutWidgets) const
{
	if (!IsValid(UserWidget) || !IsValid(UserWidget->WidgetTree) || Depth > 3)
	{
		return;
	}
	if (IsExcludedHudContainerName(UserWidget->GetName()))
	{
		return;
	}

	TArray<UWidget*> LocalWidgets;
	UserWidget->WidgetTree->GetAllWidgets(LocalWidgets);
	for (UWidget* W : LocalWidgets)
	{
		if (!IsValid(W) || IsExcludedHudContainerName(W->GetName()))
		{
			continue;
		}
		OutWidgets.Add(W);
		if (Depth < 3)
		{
			if (UUserWidget* NestedUserWidget = Cast<UUserWidget>(W))
			{
				CollectWidgetsRecursive(NestedUserWidget, Depth + 1, OutWidgets);
			}
		}
	}
}

void FCupSledVanillaHudAdapter::RestoreGroup(EHideGroup Group)
{
	for (auto It = SavedWidgets.CreateIterator(); It; ++It)
	{
		if (It.Value().Group != Group)
		{
			continue;
		}
		if (UWidget* W = It.Key().Get(); IsValid(W))
		{
			if (W->GetVisibility() == ESlateVisibility::Collapsed &&
			    It.Value().OriginalVisibility != ESlateVisibility::Collapsed)
			{
				W->SetVisibility(It.Value().OriginalVisibility);
			}
		}
		It.RemoveCurrent();
	}
}

void FCupSledVanillaHudAdapter::RestoreHudFlags(AFGHUD* HUD)
{
	if (!IsValid(HUD) || HUD->IsActorBeingDestroyed())
	{
		bAppliedPartialPumpiMode = false;
		return;
	}

	if (bAppliedPartialPumpiMode)
	{
		HUD->SetPartialPumpiMode(bSavedPartialPumpiMode);
		bAppliedPartialPumpiMode = false;
	}
}

void FCupSledVanillaHudAdapter::ApplyCollapseToMatching(UUserWidget* RootWidget, const UWidget* PawnHudPtr,
                                                        const bool bGroupEnabled[5])
{
	if (!IsValid(RootWidget))
	{
		return;
	}

	TArray<UWidget*> AllWidgets;
	AllWidgets.Add(RootWidget);
	CollectWidgetsRecursive(RootWidget, 0, AllWidgets);

	for (UWidget* W : AllWidgets)
	{
		if (!IsValid(W))
		{
			continue;
		}

		const FString Name = W->GetName();
		if (IsExcludedHudContainerName(Name))
		{
			continue;
		}

		EHideGroup MatchedGroup = EHideGroup::Tooltips;
		bool bMatched = false;

		if (W == PawnHudPtr || Name.Contains(TEXT("Widget_Vehicle"), ESearchCase::IgnoreCase))
		{
			MatchedGroup = EHideGroup::VehicleHud;
			bMatched = true;
		}
		else if (W->IsA<UFGButtonHintBar>() || Name.Equals(TEXT("mHUDHints"), ESearchCase::IgnoreCase) ||
		         Name.Contains(TEXT("HintContainer"), ESearchCase::IgnoreCase) ||
		         Name.Contains(TEXT("ButtonHintBar"), ESearchCase::IgnoreCase) ||
		         Name.Contains(TEXT("KeybindingHint"), ESearchCase::IgnoreCase) ||
		         Name.Contains(TEXT("HiddenHUD"), ESearchCase::IgnoreCase) ||
		         Name.Contains(TEXT("ShowHUD"), ESearchCase::IgnoreCase) ||
		         Name.Contains(TEXT("PlayerInteractionMessages"), ESearchCase::IgnoreCase) ||
		         Name.Contains(TEXT("PlayerPickupToggle"), ESearchCase::IgnoreCase) ||
		         Name.Contains(TEXT("HUDNotificationContainer"), ESearchCase::IgnoreCase))
		{
			MatchedGroup = EHideGroup::Tooltips;
			bMatched = true;
		}
		else if (Name.Contains(TEXT("Widget_Compass"), ESearchCase::IgnoreCase))
		{
			MatchedGroup = EHideGroup::Compass;
			bMatched = true;
		}
		else if (Name.Equals(TEXT("BPW_Crosshair"), ESearchCase::IgnoreCase) ||
		         Name.Contains(TEXT("Crosshair"), ESearchCase::IgnoreCase))
		{
			MatchedGroup = EHideGroup::Crosshair;
			bMatched = true;
		}
		else if (Name.Equals(TEXT("mBodySlotOverlay"), ESearchCase::IgnoreCase) ||
		         Name.Equals(TEXT("mHandSlotOverlay"), ESearchCase::IgnoreCase) ||
		         Name.Equals(TEXT("mShoppingListWidget"), ESearchCase::IgnoreCase) ||
		         Name.Equals(TEXT("mTutorialInfoSlot"), ESearchCase::IgnoreCase) ||
		         Name.Contains(TEXT("EquipmentHUD"), ESearchCase::IgnoreCase))
		{
			MatchedGroup = EHideGroup::SideHud;
			bMatched = true;
		}

		if (!bMatched || !bGroupEnabled[static_cast<uint8>(MatchedGroup)])
		{
			continue;
		}

		if (!SavedWidgets.Contains(W))
		{
			FSavedWidgetEntry Saved;
			Saved.OriginalVisibility = W->GetVisibility();
			Saved.Group = MatchedGroup;
			SavedWidgets.Add(W, Saved);
		}
		if (W->GetVisibility() != ESlateVisibility::Collapsed)
		{
			W->SetVisibility(ESlateVisibility::Collapsed);
		}
	}
}
#endif

void FCupSledVanillaHudAdapter::Update(AFGPlayerController* FGPC, bool bShouldApplyHiding,
                                       const CupSled::Core::FSledHudStyleConfig& HudCfg)
{
#if UE_SERVER
	(void)FGPC;
	(void)bShouldApplyHiding;
	(void)HudCfg;
	return;
#else
	if (IsRunningDedicatedServer() || !IsValid(FGPC) || !FGPC->IsLocalController())
	{
		RestoreAll(FGPC, false);
		return;
	}

	AFGHUD* HUD = Cast<AFGHUD>(FGPC->GetHUD());
	if (LastHud.Get() != HUD)
	{
		if (LastHud.IsValid())
		{
			RestoreHudFlags(LastHud.Get());
		}
		else
		{
			bAppliedPartialPumpiMode = false;
		}
		LastHudPawn.Reset();
		LastPawnHud.Reset();
	}
	LastHud = HUD;

	if (!bShouldApplyHiding)
	{
		RestoreAll(FGPC, false);
		return;
	}

	UUserWidget* PawnHUD = IsValid(HUD) ? HUD->GetPawnHUD() : nullptr;
	if (IsValid(HUD))
	{
		if (HudCfg.bHideAllVanillaHud)
		{
			APawn* CurPawn = FGPC->GetPawn();
			if (!bAppliedPartialPumpiMode)
			{
				bSavedPartialPumpiMode = HUD->GetPartialPumpiMode();
				bAppliedPartialPumpiMode = true;
			}
			else if ((LastHudPawn.Get() != CurPawn || LastPawnHud.Get() != PawnHUD) && HUD->GetPartialPumpiMode())
			{
				// Re-broadcast PartialPumpiMode across pawn swaps or late PawnHUD widget creation
				// (e.g. ragdoll wipeouts) so newly constructed widgets receive the hide signal.
				HUD->SetPartialPumpiMode(false);
				HUD->SetPartialPumpiMode(true);
			}
			LastHudPawn = CurPawn;
			LastPawnHud = PawnHUD;
			if (!HUD->GetPartialPumpiMode())
			{
				HUD->SetPartialPumpiMode(true);
			}
		}
		else if (bAppliedPartialPumpiMode)
		{
			HUD->SetPartialPumpiMode(bSavedPartialPumpiMode);
			bAppliedPartialPumpiMode = false;
			LastHudPawn.Reset();
			LastPawnHud.Reset();
		}
	}

	const bool bGroupEnabled[5] = {HudCfg.bHideVanillaTooltips || HudCfg.bHideAllVanillaHud,
	                               HudCfg.bHideVanillaVehicleHud || HudCfg.bHideAllVanillaHud,
	                               HudCfg.bHideVanillaCompass || HudCfg.bHideAllVanillaHud,
	                               HudCfg.bHideVanillaCrosshair || HudCfg.bHideAllVanillaHud,
	                               HudCfg.bHideVanillaSideHud || HudCfg.bHideAllVanillaHud};

	for (uint8 g = 0; g < 5; ++g)
	{
		if (!bGroupEnabled[g])
		{
			RestoreGroup(static_cast<EHideGroup>(g));
		}
	}

	// Prune stale weak entries
	for (auto It = SavedWidgets.CreateIterator(); It; ++It)
	{
		if (!It.Key().IsValid())
		{
			It.RemoveCurrent();
		}
	}

	const bool bAnyGroupEnabled =
	    bGroupEnabled[0] || bGroupEnabled[1] || bGroupEnabled[2] || bGroupEnabled[3] || bGroupEnabled[4];
	if (!bAnyGroupEnabled)
	{
		return;
	}

	UFGGameUI* GameUI = FGPC->GetGameUI();

	ApplyCollapseToMatching(GameUI, PawnHUD, bGroupEnabled);
	ApplyCollapseToMatching(PawnHUD, PawnHUD, bGroupEnabled);
#endif
}

void FCupSledVanillaHudAdapter::RestoreAll(AFGPlayerController* FGPC, bool bWorldTearingDown)
{
#if UE_SERVER
	(void)FGPC;
	(void)bWorldTearingDown;
	return;
#else
	if (!bWorldTearingDown && !GExitPurge)
	{
		AFGHUD* HUD = IsValid(FGPC) ? Cast<AFGHUD>(FGPC->GetHUD()) : LastHud.Get();
		for (uint8 g = 0; g < 5; ++g)
		{
			RestoreGroup(static_cast<EHideGroup>(g));
		}

		if (LastHud.IsValid() && LastHud.Get() != HUD)
		{
			RestoreHudFlags(LastHud.Get());
		}
		RestoreHudFlags(HUD);
	}

	SavedWidgets.Empty();
	LastHud.Reset();
	LastHudPawn.Reset();
	LastPawnHud.Reset();
	bAppliedPartialPumpiMode = false;
#endif
}
