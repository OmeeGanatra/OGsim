using UnrealBuildTool;

public class HiggsNH : ModuleRules
{
	public HiggsNH(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PublicDependencyModuleNames.AddRange(new[] { "RenderCore", "RHI",
			"Core", "CoreUObject", "Engine", "InputCore", "EnhancedInput",
			"ChaosVehicles", "PhysicsCore", "ProceduralMeshComponent", "Json", "AssetRegistry", "UMG", "Slate", "SlateCore"
		});
	}
}
