#include "Engine/CupSledNetConfigActor.h"

#include "Core/SledConfigJson.h"
#include "CupSledLog.h"
#include "CupSledSubsystem.h"
#include "Engine/World.h"
#include "Net/UnrealNetwork.h"

ACupSledNetConfigActor::ACupSledNetConfigActor()
{
	bReplicates = true;
	bAlwaysRelevant = true;
	SetReplicatingMovement(false);
	SetNetUpdateFrequency(2.0f);
	SetCanBeDamaged(false);
	PrimaryActorTick.bCanEverTick = false;
}

void ACupSledNetConfigActor::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ACupSledNetConfigActor, ReplicatedConfigJson);
	DOREPLIFETIME(ACupSledNetConfigActor, ConfigRevision);
}

void ACupSledNetConfigActor::BroadcastConfig(const CupSled::Core::FSledTuningConfig& Config)
{
	if (!HasAuthority())
	{
		return;
	}

	const std::string Serialized = CupSled::Core::SerializeConfigToJson(Config);
	const FString NewJson = UTF8_TO_TCHAR(Serialized.c_str());
	if (NewJson == ReplicatedConfigJson && ConfigRevision > 0)
	{
		return;
	}
	ReplicatedConfigJson = NewJson;
	++ConfigRevision;
	ForceNetUpdate();
}

void ACupSledNetConfigActor::OnRep_ConfigJson()
{
	if (HasAuthority())
	{
		return;
	}

	const FTCHARToUTF8 Utf8(*ReplicatedConfigJson);
	const CupSled::Core::FSledConfigParseResult Parsed =
	    CupSled::Core::DeserializeConfigFromJson(std::string(Utf8.Get(), Utf8.Length()));

	if (!Parsed.bOk)
	{
		UE_LOG(LogFactoryCartSledding, Warning, TEXT("Failed to parse replicated sled config (rev %d): %s"),
		       ConfigRevision, UTF8_TO_TCHAR(Parsed.Error.c_str()));
		return;
	}

	if (UCupSledSubsystem* Sub = GetWorld() ? GetWorld()->GetSubsystem<UCupSledSubsystem>() : nullptr; IsValid(Sub))
	{
		Sub->ApplyReplicatedConfig(Parsed.Config);
	}
}
