using UnrealBuildTool;

public class PsyUnreal : ModuleRules
{
    public PsyUnreal(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        PublicDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine" });
        PrivateDependencyModuleNames.AddRange(new[] { "Json", "WebSockets", "SlateCore", "ApplicationCore" });
    }
}
