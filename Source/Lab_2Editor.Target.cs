using UnrealBuildTool;

public class Lab_2EditorTarget : TargetRules
{
    public Lab_2EditorTarget(TargetInfo Target) : base(Target)
    {
        Type = TargetType.Editor;
        DefaultBuildSettings = BuildSettingsVersion.Latest;
        IncludeOrderVersion = EngineIncludeOrderVersion.Latest;
        ExtraModuleNames.Add("Lab_2");
    }
}
