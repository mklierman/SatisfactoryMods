using UnrealBuildTool;

public class SnowGlobes : ModuleRules
{
	public SnowGlobes(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		CppStandard = CppStandardVersion.Cpp20;

		PublicDependencyModuleNames.AddRange(new string[] {
			"Core", "CoreUObject",
			"Engine",
			"FactoryGame", "SML"
		});

		PrivateDependencyModuleNames.AddRange(new string[] {
			"AbstractInstance",
			"Chaos",
			"Foliage",
			"Landscape",
			"MeshDescription",
			"Niagara",
			"ProceduralMeshComponent",
			"RenderCore",
			"RHI",
			"StaticMeshDescription",
			"UMG"
		});
	}
}
