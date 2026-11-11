using UnrealBuildTool;

public class OgNH : ModuleRules
{
	public OgNH(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PublicDependencyModuleNames.AddRange(new[] { "RenderCore", "RHI",
			"Core", "CoreUObject", "Engine", "InputCore", "EnhancedInput",
			"ChaosVehicles", "PhysicsCore", "ProceduralMeshComponent", "Json", "AssetRegistry", "UMG", "Slate", "SlateCore"
		});
	}
}
