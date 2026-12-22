using System.Collections.Generic;

namespace RB2Launcher;

public sealed record UpdateManifest(LauncherUpdate Launcher, GameUpdate? Game, IReadOnlyList<string> Notes)
{
	public ContentInfo? Content { get; init; }
}
