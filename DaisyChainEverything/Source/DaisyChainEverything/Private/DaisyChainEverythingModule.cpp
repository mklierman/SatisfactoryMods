#include "DaisyChainEverythingModule.h"
#include "Patching/NativeHookManager.h"
#include "Buildables/FGBuildable.h"
#include "Components/ActorComponent.h"
#include "FGPowerConnectionComponent.h"
#include "Buildables/FGBuildablePowerPole.h"
#include "Hologram/FGBuildableHologram.h"
#include "SessionSettings/SessionSettingsManager.h"

DEFINE_LOG_CATEGORY(DaisyChainEverythingModule_Log);

void FDaisyChainEverythingModule::StartupModule() {
	AFGBuildable* bCDO = GetMutableDefault<AFGBuildable>();
#if !WITH_EDITOR
	SUBSCRIBE_METHOD_VIRTUAL_AFTER(AFGBuildable::BeginPlay, bCDO, [](AFGBuildable* self)
		{
			ApplyConnectionLimit(self);
		});

	AFGBuildableHologram* hg = GetMutableDefault<AFGBuildableHologram>();
	SUBSCRIBE_METHOD_VIRTUAL(AFGBuildableHologram::ConfigureComponents, hg, [](auto& scope, const AFGBuildableHologram* self, AFGBuildable* inBuildable)
		{
			if (inBuildable && inBuildable->HasAuthority() && self->IsUpgrade())
			{
				// Vanilla destroys wires that cannot fit on the replacement connector.
				ApplyConnectionLimit(inBuildable);
			}
		});
#endif
}

void FDaisyChainEverythingModule::ApplyConnectionLimit(AFGBuildable* buildable)
{
	USessionSettingsManager* SessionSettings = buildable->GetWorld()->GetSubsystem<USessionSettingsManager>();
	auto minConnections = (int)SessionSettings->GetFloatOptionValue("DaisyChainEverything.MinConnections");
	auto IgnorePowerPoles = SessionSettings->GetBoolOptionValue("DaisyChainEverything.IgnorePowerPolesBool");
	if (IgnorePowerPoles && Cast<AFGBuildablePowerPole>(buildable))
	{
		return;
	}

	TInlineComponentArray<UFGPowerConnectionComponent*> powerConns(buildable);
	for (int i = 0; i < powerConns.Num(); i++)
	{
		if (powerConns[i]->mMaxNumConnectionLinks < minConnections)
		{
			powerConns[i]->mMaxNumConnectionLinks = minConnections;
		}
	}
}


IMPLEMENT_GAME_MODULE(FDaisyChainEverythingModule, DaisyChainEverything);
