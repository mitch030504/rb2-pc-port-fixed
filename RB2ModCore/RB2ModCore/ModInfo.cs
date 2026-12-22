using System.Collections.Generic;
using System.IO;

namespace RB2ModCore;

public sealed record ModInfo(string Path, string Name, string Author, string Version, string Description, string Created, IReadOnlyList<PackageInfo> Packages, byte[]? Preview)
{
	public string FileName => System.IO.Path.GetFileName(Path);
}
