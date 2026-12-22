using System;
using System.IO;
using System.Linq;

namespace RB2ModCore;

public sealed record GbFile(int Id, string Name, long Size, string DownloadUrl, string Md5, DateTimeOffset Added, string Version, string Description, bool Clean, int Downloads)
{
	public bool IsRb2Mod => Name.EndsWith(".rb2mod", StringComparison.OrdinalIgnoreCase);

	public bool IsArchive => Enumerable.Contains(GameBananaClient.Archives, Path.GetExtension(Name).ToLowerInvariant());
}
