using System;
using System.Collections.Generic;

namespace RB2Launcher;

public sealed record GameUpdate(string Version, string ExeSha256, string ZipName, string ZipSha256, string DownloadUrl, IReadOnlyList<string> Delete, IReadOnlyList<ConfigLine> Config)
{
	public string Base { get; init; } = "0.9";

	public bool NeedsFullDownload { get; init; }

	public string? FullUrl { get; init; }

	public IReadOnlyList<string> KnownZips { get; init; } = Array.Empty<string>();
}
