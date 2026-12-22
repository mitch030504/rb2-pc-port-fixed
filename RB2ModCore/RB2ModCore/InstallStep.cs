namespace RB2ModCore;

public sealed record InstallStep(PackageInfo Package, int TargetId, string Note)
{
	public bool Moves => TargetId != Package.Id;
}
