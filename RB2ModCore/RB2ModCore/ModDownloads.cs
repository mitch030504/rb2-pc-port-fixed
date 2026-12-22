using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Runtime.InteropServices;
using System.Text.Json;
using SharpCompress.Archives;

namespace RB2ModCore;

public static class ModDownloads
{
	private static readonly JsonSerializerOptions Options = new JsonSerializerOptions
	{
		WriteIndented = true
	};

	public static string Folder(GameInstall game)
	{
		return Path.Combine(game.Modloader, "ModManager", "Downloads");
	}

	private static string SourcesFile(GameInstall game)
	{
		return Path.Combine(game.Modloader, "ModManager", "gamebanana.json");
	}

	public static List<GbInstall> Sources(GameInstall game)
	{
		try
		{
			string path = SourcesFile(game);
			return File.Exists(path) ? (JsonSerializer.Deserialize<List<GbInstall>>(File.ReadAllText(path), Options) ?? new List<GbInstall>()) : new List<GbInstall>();
		}
		catch (Exception ex) when ((ex is IOException || ex is JsonException || ex is UnauthorizedAccessException) ? true : false)
		{
			return new List<GbInstall>();
		}
	}

	public static void Record(GameInstall game, string installedFile, string name, GbMod mod, GbFile file, string kind = "rb2mod")
	{
		List<GbInstall> list = (from s in Sources(game)
			where !s.File.Equals(installedFile, StringComparison.OrdinalIgnoreCase) || !(s.Kind == kind)
			select s).ToList();
		list.Add(new GbInstall(installedFile, name, mod.Id, file.Id, file.Md5, mod.Version, file.Added, DateTimeOffset.Now, kind));
		Directory.CreateDirectory(Path.GetDirectoryName(SourcesFile(game)));
		string text = SourcesFile(game) + ".tmp";
		File.WriteAllText(text, JsonSerializer.Serialize(list, Options));
		File.Move(text, SourcesFile(game), overwrite: true);
	}

	public static List<string> ExtractRb2Mods(string download, string folder)
	{
		if (download.EndsWith(".rb2mod", StringComparison.OrdinalIgnoreCase))
		{
			int num = 1;
			List<string> list = new List<string>(num);
			CollectionsMarshal.SetCount(list, num);
			CollectionsMarshal.AsSpan(list)[0] = download;
			return list;
		}
		Directory.CreateDirectory(folder);
		List<string> list2 = new List<string>();
		long num2 = 0L;
		using IArchive archive = ArchiveFactory.OpenArchive(download);
		foreach (IArchiveEntry item in archive.Entries.Where((IArchiveEntry e) => !e.IsDirectory && e.Key != null))
		{
			string text = item.Key.Replace('\\', '/').Split('/')[^1];
			if (!text.EndsWith(".rb2mod", StringComparison.OrdinalIgnoreCase))
			{
				continue;
			}
			num2 += item.Size;
			if (num2 > 8589934592L)
			{
				throw new InvalidDataException("The download is larger than 8 GB.");
			}
			text = string.Concat(text.Select((char c) => (!Enumerable.Contains(Path.GetInvalidFileNameChars(), c)) ? c : '_'));
			string text2 = Path.Combine(folder, text);
			int num3 = 2;
			while (list2.Contains(text2, StringComparer.OrdinalIgnoreCase))
			{
				text2 = Path.Combine(folder, $"{Path.GetFileNameWithoutExtension(text)}_{num3}{".rb2mod"}");
				num3++;
			}
			using (Stream stream = item.OpenEntryStream())
			{
				using FileStream destination = File.Create(text2);
				stream.CopyTo(destination);
			}
			list2.Add(text2);
		}
		if (list2.Count == 0)
		{
			throw new InvalidDataException("The download has no .rb2mod file: it isn't made for the Mod Manager.");
		}
		return list2;
	}
}
