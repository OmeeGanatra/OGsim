using UnrealBuildTool;

public class OgSim : ModuleRules
{
	public OgSim(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PublicDependencyModuleNames.AddRange(new[] { "ApplicationCore", "RenderCore", "RHI",
			"Core", "CoreUObject", "Engine", "InputCore", "EnhancedInput",
			"ChaosVehicles", "PhysicsCore", "ProceduralMeshComponent", "Json", "AssetRegistry", "UMG", "Slate", "SlateCore"
		});
	}
}
