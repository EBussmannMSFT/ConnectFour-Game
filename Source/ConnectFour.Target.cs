using UnrealBuildTool;
using System.Collections.Generic;

public class ConnectFourTarget : TargetRules
{
	public ConnectFourTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Game;
		DefaultBuildSettings = BuildSettingsVersion.Latest;
		IncludeOrderVersion = EngineIncludeOrderVersion.Latest;
		ExtraModuleNames.Add("ConnectFour");
	}
}
