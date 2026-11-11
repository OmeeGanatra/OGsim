using UnrealBuildTool;

public class HiggsNHEditorTarget : TargetRules
{
	public HiggsNHEditorTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Editor;
		DefaultBuildSettings = BuildSettingsVersion.Latest;
		IncludeOrderVersion = EngineIncludeOrderVersion.Latest;
		ExtraModuleNames.AddRange(new[] { "HiggsNH", "HiggsNHEditor" });
	}
}
