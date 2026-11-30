#pragma once

#include "CoreMinimal.h"
#include "Modules/ModuleManager.h"

class IConsoleObject;

class FFactoryCartSleddingModule : public IModuleInterface
{
  public:
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;

  private:
	TArray<IConsoleObject*> ConsoleHandles;
};
