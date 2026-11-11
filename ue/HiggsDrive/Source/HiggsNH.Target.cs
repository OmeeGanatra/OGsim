using UnrealBuildTool;

public class HiggsNHTarget : TargetRules
{
	public HiggsNHTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Game;
		DefaultBuildSettings = BuildSettingsVersion.Latest;
		IncludeOrderVersion = EngineIncludeOrderVersion.Latest;
		ExtraModuleNames.Add("HiggsNH");
	}
}
