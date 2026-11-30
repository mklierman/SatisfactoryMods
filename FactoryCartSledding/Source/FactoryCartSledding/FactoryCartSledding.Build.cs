using UnrealBuildTool;

public class FactoryCartSledding : ModuleRules
{
	public FactoryCartSledding(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		CppStandard = CppStandardVersion.Cpp20;

		// Match Satisfactory 1.2 Shipping binaries
		PublicDefinitions.Add("WITH_MGPU=0");
		PrivateDefinitions.Add("WITH_MGPU=0");

		PublicDependencyModuleNames.AddRange(new string[] {
			"ApplicationCore",
			"Core",
			"CoreUObject",
			"Engine",
			"InputCore",
			"EnhancedInput",
			"PhysicsCore",
			"Chaos",
			"ChaosCore",
			"ChaosSolverEngine",
			"ChaosVehicles",
			"ChaosVehiclesCore",
			"Json",
			"JsonUtilities",
			"NetCore",
			"Slate",
			"SlateCore",
			"UMG",
			"DummyHeaders",
			"FactoryGame",
			"SML"
		});

		PrivateDependencyModuleNames.AddRange(new string[] {
			"AbstractInstance"
		});

		if (Target.Type != TargetType.Server)
		{
			PrivateDependencyModuleNames.Add("AkAudio");
		}
	}
}
