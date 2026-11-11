using UnrealBuildTool;

public class OgNHEditor : ModuleRules
{
	public OgNHEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PublicDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine" });
		PrivateDependencyModuleNames.AddRange(new[] { "UnrealEd", "PhysicsUtilities", "AssetTools", "AssetRegistry" });
	}
}
