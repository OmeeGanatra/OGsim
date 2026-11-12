using UnrealBuildTool;

public class OgSimEditorTarget : TargetRules
{
	public OgSimEditorTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Editor;
		DefaultBuildSettings = BuildSettingsVersion.Latest;
		IncludeOrderVersion = EngineIncludeOrderVersion.Latest;
		ExtraModuleNames.AddRange(new[] { "OgSim", "OgSimEditor" });
	}
}
