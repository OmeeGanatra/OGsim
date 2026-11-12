using UnrealBuildTool;

public class OgSimEditor : ModuleRules
{
	public OgSimEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PublicDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine" });
		PrivateDependencyModuleNames.AddRange(new[] { "UnrealEd", "PhysicsUtilities", "AssetTools", "AssetRegistry" });
	}
}
