#include "Engine/CupSledChatCommands.h"

#include "Command/CommandSender.h"
#include "CupSledSubsystem.h"
#include "Engine/World.h"
#include "FGCharacterPlayer.h"
#include "FGDriveablePawn.h"
#include "FGPlayerController.h"

namespace
{
EExecutionStatus ExecuteSledRespawnChat(UCommandSender* Sender, bool bSummitStart)
{
	if (!IsValid(Sender) || !Sender->IsPlayerSender())
	{
		return EExecutionStatus::UNCOMPLETED;
	}
	AFGPlayerController* FGPC = Sender->GetPlayer();
	if (!IsValid(FGPC) || !FGPC->HasAuthority())
	{
		return EExecutionStatus::UNCOMPLETED;
	}

	APawn* Pawn = FGPC->GetPawn();
	AFGCharacterPlayer* Player = Cast<AFGCharacterPlayer>(Pawn);
	if (!IsValid(Player))
	{
		if (AFGDriveablePawn* Driveable = Cast<AFGDriveablePawn>(Pawn))
		{
			Player = Driveable->GetDriver();
		}
	}
	if (!IsValid(Player))
	{
		Sender->SendChatMessage(TEXT("FactoryCartSledding: Could not resolve player pioneer to respawn."),
		                        FLinearColor::Red);
		return EExecutionStatus::UNCOMPLETED;
	}

	UWorld* World = FGPC->GetWorld();
	UCupSledSubsystem* Sub = IsValid(World) ? World->GetSubsystem<UCupSledSubsystem>() : nullptr;
	if (!IsValid(Sub))
	{
		Sender->SendChatMessage(TEXT("FactoryCartSledding: Sled subsystem unavailable."), FLinearColor::Red);
		return EExecutionStatus::UNCOMPLETED;
	}

	FString StatusMessage;
	const bool bOk = Sub->RespawnPlayerToPointOnAuthority(Player, bSummitStart, StatusMessage);
	Sender->SendChatMessage(StatusMessage.IsEmpty() ? (bOk ? TEXT("Respawned.") : TEXT("No Respawn Points found."))
	                                                : StatusMessage,
	                        bOk ? FLinearColor::Green : FLinearColor::Yellow);
	return bOk ? EExecutionStatus::COMPLETED : EExecutionStatus::UNCOMPLETED;
}
} // namespace

ACupSledTopChatCommand::ACupSledTopChatCommand()
{
	bOnlyUsableByPlayer = true;
	MinNumberOfArguments = 0;
	CommandName = TEXT("top");
	Aliases = {TEXT("start"), TEXT("summit"), TEXT("restart"), TEXT("sledtop")};
	Usage = INVTEXT("/top - Warp on a sled to the Summit Start Respawn Point.");
}

EExecutionStatus ACupSledTopChatCommand::ExecuteCommand_Implementation(UCommandSender* Sender,
                                                                       const TArray<FString>& /*Arguments*/,
                                                                       const FString& /*Label*/)
{
	return ExecuteSledRespawnChat(Sender, true);
}

ACupSledRespawnChatCommand::ACupSledRespawnChatCommand()
{
	bOnlyUsableByPlayer = true;
	MinNumberOfArguments = 0;
	CommandName = TEXT("respawn");
	Aliases = {TEXT("cp"), TEXT("checkpoint")};
	Usage = INVTEXT("/respawn - Warp on a sled to your last or nearest Respawn Point.");
}

EExecutionStatus ACupSledRespawnChatCommand::ExecuteCommand_Implementation(UCommandSender* Sender,
                                                                           const TArray<FString>& /*Arguments*/,
                                                                           const FString& /*Label*/)
{
	return ExecuteSledRespawnChat(Sender, false);
}
