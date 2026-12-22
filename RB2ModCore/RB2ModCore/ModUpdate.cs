namespace RB2ModCore;

public sealed record ModUpdate(GbInstall Installed, GbFile File, string Version);
