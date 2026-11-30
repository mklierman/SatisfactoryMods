#pragma once

#include "CoreMinimal.h"
#include "Core/SledHudConfig.h"

class AFGHUD;
class AFGPlayerController;
class APawn;
class UUserWidget;
class UWidget;

enum class ESlateVisibility : uint8;

/**
 * Client-only adapter that safely collapses selected vanilla Satisfactory HUD elements
 * (tooltips/button hint bars, vehicle overlay, compass, crosshair, equipment/to-do side HUD,
 * or full HUD mode) while sledding, and cleanly restores original visibilities whenever disabled,
 * exiting the cart, opening menus, or tearing down the world.
 */
class FCupSledVanillaHudAdapter
{
  public:
	void Update(AFGPlayerController* FGPC, bool bShouldApplyHiding, const CupSled::Core::FSledHudStyleConfig& HudCfg);

	void RestoreAll(AFGPlayerController* FGPC, bool bWorldTearingDown);

  private:
#if !UE_SERVER
	enum class EHideGroup : uint8
	{
		Tooltips = 0,
		VehicleHud,
		Compass,
		Crosshair,
		SideHud
	};

	struct FSavedWidgetEntry
	{
		ESlateVisibility OriginalVisibility;
		EHideGroup Group = EHideGroup::Tooltips;
	};

	void ApplyCollapseToMatching(UUserWidget* RootWidget, const UWidget* PawnHudPtr, const bool bGroupEnabled[5]);
	void CollectWidgetsRecursive(UUserWidget* UserWidget, int32 Depth, TArray<UWidget*>& OutWidgets) const;
	void RestoreGroup(EHideGroup Group);
	void RestoreHudFlags(AFGHUD* HUD);

	TMap<TWeakObjectPtr<UWidget>, FSavedWidgetEntry> SavedWidgets;
	TWeakObjectPtr<AFGHUD> LastHud;
	TWeakObjectPtr<APawn> LastHudPawn;
	TWeakObjectPtr<UUserWidget> LastPawnHud;
	bool bAppliedPartialPumpiMode = false;
	bool bSavedPartialPumpiMode = false;
#endif
};
