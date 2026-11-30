#include "FactoryCartSleddingModule.h"

#include "Core/SledConfigJson.h"
#include "CupSledLog.h"
#include "CupSledSubsystem.h"
#include "Engine/CupSledCameraAdapter.h"
#include "Engine/CupSledTricksitCamBuildable.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "UObject/CoreRedirects.h"

#define LOCTEXT_NAMESPACE "FFactoryCartSleddingModule"

namespace
{
UCupSledSubsystem* GetActiveSledSubsystem()
{
	if (GEngine && GEngine->GameViewport && IsValid(GEngine->GameViewport->GetWorld()))
	{
		return GEngine->GameViewport->GetWorld()->GetSubsystem<UCupSledSubsystem>();
	}
	if (GEngine)
	{
		for (const FWorldContext& Ctx : GEngine->GetWorldContexts())
		{
			UWorld* W = Ctx.World();
			if (IsValid(W) && (W->WorldType == EWorldType::Game || W->WorldType == EWorldType::PIE))
			{
				if (UCupSledSubsystem* Sub = W->GetSubsystem<UCupSledSubsystem>(); IsValid(Sub))
				{
					return Sub;
				}
			}
		}
	}
	return nullptr;
}
} // namespace

void FFactoryCartSleddingModule::StartupModule()
{
	const FCoreRedirect SaveRedirects[] = {
	    {ECoreRedirectFlags::Type_Package, TEXT("/Script/CupSleddingRedux"), TEXT("/Script/FactoryCartSledding")},
	};
	FCoreRedirects::AddRedirectList(SaveRedirects, TEXT("FactoryCartSledding"));

	UE_LOG(LogFactoryCartSledding, Log, TEXT("FactoryCartSledding %s initialized."), CUPSLED_MOD_VERSION_STR);

	auto RegisterCmd = [this](const TCHAR* Name, const TCHAR* Help, FConsoleCommandWithArgsDelegate Delegate)
	{
		if (IConsoleManager::Get().FindConsoleObject(Name) == nullptr)
		{
			if (IConsoleObject* Cmd = IConsoleManager::Get().RegisterConsoleCommand(Name, Help, Delegate, ECVF_Default))
			{
				ConsoleHandles.Add(Cmd);
			}
		}
	};

	RegisterCmd(
	    TEXT("FactoryCartSledding.Status"), TEXT("Log tracked Factory Cart sled count, tuning, and local telemetry."),
	    FConsoleCommandWithArgsDelegate::CreateLambda(
	        [](const TArray<FString>& /*Args*/)
	        {
		        const UCupSledSubsystem* Sub = GetActiveSledSubsystem();
		        if (!IsValid(Sub))
		        {
			        UE_LOG(LogFactoryCartSledding, Warning,
			               TEXT("FactoryCartSledding.Status: No active game world subsystem."));
			        return;
		        }
		        UE_LOG(LogFactoryCartSledding, Log, TEXT("FactoryCartSledding.Status: %s"), *Sub->GetStatusSummary());
	        }));

	RegisterCmd(TEXT("FactoryCartSledding.Dev"),
	            TEXT("Unlock or lock developer settings menu: FactoryCartSledding.Dev <passcode|lock>"),
	            FConsoleCommandWithArgsDelegate::CreateLambda(
	                [](const TArray<FString>& Args)
	                {
		                UCupSledSubsystem* Sub = GetActiveSledSubsystem();
		                if (!IsValid(Sub))
		                {
			                return;
		                }
		                if (Args.Num() < 1)
		                {
			                UE_LOG(LogFactoryCartSledding, Log, TEXT("CupSled: Developer mode is %s."),
			                       Sub->IsDevMenuUnlocked() ? TEXT("UNLOCKED") : TEXT("LOCKED"));
			                return;
		                }
		                if (Args[0].Equals(TEXT("lock"), ESearchCase::IgnoreCase))
		                {
			                Sub->LockDevMenu();
			                UE_LOG(LogFactoryCartSledding, Log, TEXT("CupSled: Developer mode locked."));
			                return;
		                }
		                if (Sub->TryUnlockDevMenu(Args[0]))
		                {
			                UE_LOG(LogFactoryCartSledding, Log, TEXT("CupSled: Developer mode unlocked."));
		                }
		                else
		                {
			                UE_LOG(LogFactoryCartSledding, Warning, TEXT("CupSled: Invalid passcode."));
		                }
	                }));

	auto RegisterDevCmd = [&RegisterCmd](const TCHAR* Name, const TCHAR* Help,
	                                     TFunction<void(UCupSledSubsystem*, const TArray<FString>&)> Fn)
	{
		RegisterCmd(Name, Help,
		            FConsoleCommandWithArgsDelegate::CreateLambda(
		                [Fn = MoveTemp(Fn)](const TArray<FString>& Args)
		                {
			                UCupSledSubsystem* Sub = GetActiveSledSubsystem();
			                if (!IsValid(Sub))
			                {
				                return;
			                }
			                if (!Sub->IsDevMenuUnlocked())
			                {
				                UE_LOG(LogFactoryCartSledding, Warning, TEXT("CupSled: Developer mode is locked."));
				                return;
			                }
			                Fn(Sub, Args);
		                }));
	};

	RegisterDevCmd(TEXT("FactoryCartSledding.GrindMode"),
	               TEXT("Toggle or set experimental spline grind testing mode: FactoryCartSledding.GrindMode [0|1]"),
	               [](UCupSledSubsystem* Sub, const TArray<FString>& Args)
	               {
		               bool bNewState = !Sub->GetActiveConfig().bEnableGrindTestMode;
		               if (Args.Num() >= 1)
		               {
			               bNewState = (FCString::Atoi(*Args[0]) != 0) ||
			                           Args[0].Equals(TEXT("true"), ESearchCase::IgnoreCase) ||
			                           Args[0].Equals(TEXT("on"), ESearchCase::IgnoreCase);
		               }
		               Sub->SetGrindTestMode(bNewState);
	               });

	RegisterDevCmd(TEXT("FactoryCartSledding.Preset"),
	               TEXT("Apply tuning preset: FactoryCartSledding.Preset <default|chill|hyper>"),
	               [](UCupSledSubsystem* Sub, const TArray<FString>& Args)
	               {
		               if (Args.Num() < 1)
		               {
			               UE_LOG(LogFactoryCartSledding, Log,
			                      TEXT("Usage: FactoryCartSledding.Preset <default|chill|hyper>"));
			               return;
		               }
		               FString Msg;
		               Sub->ApplyConfigPreset(Args[0], Msg);
		               UE_LOG(LogFactoryCartSledding, Log, TEXT("%s"), *Msg);
	               });

	RegisterDevCmd(
	    TEXT("FactoryCartSledding.Set"),
	    TEXT("Set a live tuning parameter: FactoryCartSledding.Set <ParamName> <Value> (omit args to list params)"),
	    [](UCupSledSubsystem* Sub, const TArray<FString>& Args)
	    {
		    if (Args.Num() < 2)
		    {
			    FString ListStr;
			    for (const std::string& Name : CupSled::Core::ListConfigParamNames())
			    {
				    if (!ListStr.IsEmpty())
				    {
					    ListStr += TEXT(", ");
				    }
				    ListStr += UTF8_TO_TCHAR(Name.c_str());
			    }
			    UE_LOG(LogFactoryCartSledding, Log, TEXT("FactoryCartSledding.Set params: %s"), *ListStr);
			    return;
		    }
		    const double Val = FCString::Atod(*Args[1]);
		    FString Msg;
		    if (Sub->SetTuningParam(Args[0], Val, Msg))
		    {
			    UE_LOG(LogFactoryCartSledding, Log, TEXT("%s"), *Msg);
		    }
		    else
		    {
			    UE_LOG(LogFactoryCartSledding, Warning, TEXT("%s"), *Msg);
		    }
	    });

	RegisterDevCmd(TEXT("FactoryCartSledding.SaveConfig"),
	               TEXT("Save active sled tuning config to Saved/FactoryCartSledding/config.json."),
	               [](UCupSledSubsystem* Sub, const TArray<FString>& /*Args*/)
	               {
		               FString OutMsg;
		               if (Sub->SaveConfigToDisk(OutMsg))
		               {
			               UE_LOG(LogFactoryCartSledding, Log, TEXT("Saved config to %s"), *OutMsg);
		               }
		               else
		               {
			               UE_LOG(LogFactoryCartSledding, Warning, TEXT("%s"), *OutMsg);
		               }
	               });

	RegisterDevCmd(TEXT("FactoryCartSledding.ReloadConfig"),
	               TEXT("Reload sled tuning config from Saved/FactoryCartSledding/config.json."),
	               [](UCupSledSubsystem* Sub, const TArray<FString>& /*Args*/)
	               {
		               FString OutMsg;
		               Sub->LoadConfigFromDisk(OutMsg);
		               UE_LOG(LogFactoryCartSledding, Log, TEXT("%s"), *OutMsg);
	               });

	RegisterDevCmd(TEXT("FactoryCartSledding.Debug"),
	               TEXT("Toggle debug probe/velocity draw: FactoryCartSledding.Debug [0|1]"),
	               [](UCupSledSubsystem* Sub, const TArray<FString>& Args)
	               {
		               bool bNewState = !Sub->IsDebugDrawEnabled();
		               if (Args.Num() >= 1)
		               {
			               bNewState = (FCString::Atoi(*Args[0]) != 0);
		               }
		               Sub->SetDebugDrawEnabled(bNewState);
		               UE_LOG(LogFactoryCartSledding, Log, TEXT("FactoryCartSledding.Debug = %s"),
		                      bNewState ? TEXT("ON") : TEXT("OFF"));
	               });

	RegisterDevCmd(
	    TEXT("FactoryCartSledding.SpawnTricksitCam"),
	    TEXT("Spawn a floating Tricksit Cam landmark ahead of the player: FactoryCartSledding.SpawnTricksitCam [Name]"),
	    [](UCupSledSubsystem* Sub, const TArray<FString>& Args)
	    {
		    const FString Name = (Args.Num() >= 1) ? FString::Join(Args, TEXT(" ")) : TEXT("Tricksit Spot");
		    if (ACupSledTricksitCamBuildable* Cam = Sub->SpawnTricksitCamForLocalPlayer(Name); IsValid(Cam))
		    {
			    UE_LOG(LogFactoryCartSledding, Log, TEXT("Spawned Tricksit Cam '%s'."), *Name);
		    }
	    });

	RegisterDevCmd(
	    TEXT("FactoryCartSledding.CleanupOffline"),
	    TEXT("Authority-only: sweep offline pioneer bodies and abandoned Factory Carts immediately."),
	    [](UCupSledSubsystem* Sub, const TArray<FString>& /*Args*/)
	    {
		    const UWorld* World = Sub->GetWorld();
		    if (!IsValid(World) || World->GetNetMode() == NM_Client)
		    {
			    UE_LOG(LogFactoryCartSledding, Warning,
			           TEXT("FactoryCartSledding.CleanupOffline: Must run on authority/server."));
			    return;
		    }
		    int32 CleanedPlayers = 0;
		    int32 CleanedCarts = 0;
		    Sub->RunOfflineAndAbandonedCleanupOnAuthority(true, 0.0, &CleanedPlayers, &CleanedCarts);
		    UE_LOG(LogFactoryCartSledding, Log,
		           TEXT("FactoryCartSledding.CleanupOffline: Removed %d offline body/bodies and %d abandoned cart(s)."),
		           CleanedPlayers, CleanedCarts);
	    });

#if CUPSLED_ENABLE_LIVE_EDITOR
	RegisterCmd(TEXT("FactoryCartSledding.Editor"),
	            TEXT("Toggle the in-game FactoryCartSledding Settings / Help Menu (also bound to F7)."),
	            FConsoleCommandWithArgsDelegate::CreateLambda(
	                [](const TArray<FString>& /*Args*/)
	                {
		                UCupSledSubsystem* Sub = GetActiveSledSubsystem();
		                if (!IsValid(Sub))
		                {
			                return;
		                }
		                Sub->ToggleLiveEditor();
	                }));
#endif
}

void FFactoryCartSleddingModule::ShutdownModule()
{
	for (IConsoleObject* Cmd : ConsoleHandles)
	{
		if (Cmd != nullptr)
		{
			IConsoleManager::Get().UnregisterConsoleObject(Cmd, false);
		}
	}
	ConsoleHandles.Empty();
	FCupSledCameraAdapter::ReleaseHooks();
	UE_LOG(LogFactoryCartSledding, Log, TEXT("FactoryCartSledding %s shutdown."), CUPSLED_MOD_VERSION_STR);
}

#undef LOCTEXT_NAMESPACE

IMPLEMENT_MODULE(FFactoryCartSleddingModule, FactoryCartSledding)
