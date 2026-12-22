namespace RB2ModCore;

public sealed record IdMove(InstalledMod Mod, PackageInfo Package, int To, string Why);
