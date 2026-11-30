#pragma once

#include "CoreMinimal.h"
#include "Command/ChatCommandInstance.h"
#include "CupSledChatCommands.generated.h"

/**
 * Chat command (/top, /start, /summit, /restart, /sledtop) warping the player to the Summit Start Respawn Point.
 */
UCLASS()
class FACTORYCARTSLEDDING_API ACupSledTopChatCommand : public AChatCommandInstance
{
	GENERATED_BODY()

  public:
	ACupSledTopChatCommand();

	virtual EExecutionStatus ExecuteCommand_Implementation(class UCommandSender* Sender,
	                                                       const TArray<FString>& Arguments,
	                                                       const FString& Label) override;
};

/**
 * Chat command (/respawn, /cp, /checkpoint) warping the player to their last or nearest Respawn Point.
 */
UCLASS()
class FACTORYCARTSLEDDING_API ACupSledRespawnChatCommand : public AChatCommandInstance
{
	GENERATED_BODY()

  public:
	ACupSledRespawnChatCommand();

	virtual EExecutionStatus ExecuteCommand_Implementation(class UCommandSender* Sender,
	                                                       const TArray<FString>& Arguments,
	                                                       const FString& Label) override;
};
