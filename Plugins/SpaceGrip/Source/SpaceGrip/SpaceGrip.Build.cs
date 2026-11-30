using UnrealBuildTool;

public class SpaceGrip : ModuleRules
{
    public SpaceGrip(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        PrivateDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine", "DeveloperSettings", "InputCore", "Slate", "SlateCore" });
    }
}
