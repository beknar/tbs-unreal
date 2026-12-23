using UnrealBuildTool;

public class TBS : ModuleRules
{
	public TBS(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		bUseUnity = false;
		PublicIncludePaths.Add(ModuleDirectory);
		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "InputCore" });
		PrivateDependencyModuleNames.AddRange(new string[] {
			"AnimationCore", "RenderCore", "RHI", "Json", "Slate", "SlateCore", "NavigationSystem", "Niagara", "MeshDescription", "StaticMeshDescription" });
		// The maps are open data, so everyone who gets the game gets them too.
		RuntimeDependencies.Add("$(ProjectDir)/data/...", StagedFileType.NonUFS);
		// The pipeline's scripts build meshes and paths through TBSTools. None of it ships.
		if (Target.bBuildEditor)
			PrivateDependencyModuleNames.AddRange(new string[] { "UnrealEd", "AssetRegistry", "PhysicsUtilities", "JsonUtilities" });
	}
}
