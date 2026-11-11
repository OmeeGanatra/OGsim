using UnrealBuildTool;

public class HiggsNHEditor : ModuleRules
{
	public HiggsNHEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PublicDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine" });
		PrivateDependencyModuleNames.AddRange(new[] { "UnrealEd", "PhysicsUtilities", "AssetTools", "AssetRegistry" });
	}
}
