using UnrealBuildTool;

public class OgNHEditorTarget : TargetRules
{
	public OgNHEditorTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Editor;
		DefaultBuildSettings = BuildSettingsVersion.Latest;
		IncludeOrderVersion = EngineIncludeOrderVersion.Latest;
		ExtraModuleNames.AddRange(new[] { "OgNH", "OgNHEditor" });
	}
}
