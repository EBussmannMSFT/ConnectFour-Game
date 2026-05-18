using UnrealBuildTool;

public class ConnectFour : ModuleRules
{
	public ConnectFour(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			"InputCore"
		});

		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"RenderCore",
			// PlayFab integration (Milestone 1+): pure C++ Client API surface.
			// PlayFabCpp transitively pulls in PlayFabCommon (runtime settings),
			// HTTP, Json and JsonUtilities — no need to list them explicitly.
			"PlayFabCpp",
			"PlayFabCommon"
		});
	}
}
