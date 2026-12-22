using System;

namespace RB2Launcher;

public sealed record LauncherUpdate(Version Version, string Asset, string Sha256);
