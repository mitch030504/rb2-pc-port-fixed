using System;
using System.Collections.Generic;
using System.IO;

namespace RB2ModCore;

public sealed class InstalledMod
{
	public required string Path { get; init; }

	public required ModSource Source { get; init; }

	public required bool Enabled { get; init; }

	public ModInfo? Info { get; init; }

	public string? Error { get; init; }

	public string Name => Info?.Name ?? System.IO.Path.GetFileNameWithoutExtension(Path);

	public IReadOnlyList<PackageInfo> Packages => Info?.Packages ?? Array.Empty<PackageInfo>();

	public ReplaceMod? Replacement { get; init; }
}
