using System;
using System.Collections.Generic;
using System.IO;
using System.IO.Compression;
using System.Linq;

namespace RB2ModCore;

public static class ChipRenders
{
	public sealed record Stale(string File, int Id, string Reason);

	private const string Manifest = "chips_generated.tsv";

	public static string Folder(GameInstall game)
	{
		return Path.Combine(game.Root, "CharacterSelect", "Chips", "Addons");
	}

	public static string RemovedRoot(GameInstall game)
	{
		return Path.Combine(ReplaceMods.RemovedRoot(game), "Chips");
	}

	public static List<Stale> Find(ModLibrary library)
	{
		string path = Folder(library.Game);
		List<Stale> list = new List<Stale>();
		if (!Directory.Exists(path))
		{
			return list;
		}
		Dictionary<int, (InstalledMod, PackageInfo)> dictionary = new Dictionary<int, (InstalledMod, PackageInfo)>();
		HashSet<int> hashSet = new HashSet<int>();
		foreach (InstalledMod mod in library.Mods)
		{
			foreach (PackageInfo item in mod.Packages.Where((PackageInfo p) => p.Kind == "character"))
			{
				foreach (FormInfo form in item.Forms)
				{
					if (mod.Source == ModSource.Package)
					{
						dictionary.TryAdd(form.Id, (mod, item));
					}
					else
					{
						hashSet.Add(form.Id);
					}
				}
			}
		}
		foreach (FormInfo item2 in library.GameRoster.SelectMany((InstalledMod m) => m.Packages).SelectMany((PackageInfo p) => p.Forms))
		{
			hashSet.Add(item2.Id);
		}
		foreach (string item3 in Directory.EnumerateFiles(path, "chara_chips_*.png"))
		{
			if (!int.TryParse(Path.GetFileNameWithoutExtension(item3).Substring("chara_chips_".Length), out var result) || hashSet.Contains(result))
			{
				continue;
			}
			if (!dictionary.TryGetValue(result, out var value))
			{
				list.Add(new Stale(item3, result, "no installed character has this ID"));
			}
			else if (!(File.GetLastWriteTimeUtc(item3) >= File.GetLastWriteTimeUtc(value.Item1.Path)))
			{
				byte[] array = OwnChip(value.Item1.Path, value.Item2, result);
				if (array != null && !array.AsSpan().SequenceEqual(File.ReadAllBytes(item3)))
				{
					list.Add(new Stale(item3, result, "another picture than " + value.Item1.Info?.FileName + "'s own, and older"));
				}
			}
		}
		return list;
	}

	public static List<string> Tidy(ModLibrary library)
	{
		List<string> list = new List<string>();
		List<Stale> list2 = Find(library);
		if (list2.Count == 0)
		{
			return list;
		}
		string text = RemovedRoot(library.Game);
		Directory.CreateDirectory(text);
		HashSet<string> moved = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
		foreach (Stale item in list2)
		{
			string fileNameWithoutExtension = Path.GetFileNameWithoutExtension(item.File);
			string text2 = Path.Combine(text, $"{fileNameWithoutExtension}_{DateTime.Now:yyyyMMdd_HHmmss}.png");
			int num = 2;
			while (File.Exists(text2))
			{
				text2 = Path.Combine(text, $"{fileNameWithoutExtension}_{DateTime.Now:yyyyMMdd_HHmmss}_{num}.png");
				num++;
			}
			try
			{
				File.Move(item.File, text2);
				moved.Add(fileNameWithoutExtension);
				list.Add(Path.GetFileName(item.File) + ": " + item.Reason);
			}
			catch (IOException)
			{
			}
			catch (UnauthorizedAccessException)
			{
			}
		}
		string path = Path.Combine(Folder(library.Game), "chips_generated.tsv");
		if (moved.Count > 0 && File.Exists(path))
		{
			try
			{
				string[] contents = (from line in File.ReadAllLines(path)
					where !moved.Contains(line.Split('\t')[0])
					select line).ToArray();
				File.WriteAllLines(path, contents);
			}
			catch (IOException)
			{
			}
			catch (UnauthorizedAccessException)
			{
			}
		}
		return list;
	}

	private static byte[]? OwnChip(string rb2mod, PackageInfo package, int id)
	{
		try
		{
			using ZipArchive zipArchive = ZipFile.OpenRead(rb2mod);
			string text = "Characters/" + package.Folder + "/Forms/";
			List<(int, ZipArchiveEntry)> list = new List<(int, ZipArchiveEntry)>();
			foreach (ZipArchiveEntry entry in zipArchive.Entries)
			{
				string text2 = entry.FullName.Replace('\\', '/');
				if (!text2.StartsWith(text, StringComparison.OrdinalIgnoreCase))
				{
					continue;
				}
				string[] array = text2.Substring(text.Length).Split('/');
				if (array.Length == 3 && array[0].StartsWith($"{id}_", StringComparison.Ordinal) && array[1].Equals("CharacterSelect", StringComparison.OrdinalIgnoreCase) && array[2].EndsWith(".png", StringComparison.OrdinalIgnoreCase))
				{
					string text3 = array[2];
					int num = ((!text3.Equals($"charsel_chip_{id}.png", StringComparison.OrdinalIgnoreCase)) ? (text3.StartsWith("charsel_chip_", StringComparison.OrdinalIgnoreCase) ? 1 : (text3.Equals($"chara_chips_{id:000}.png", StringComparison.OrdinalIgnoreCase) ? 2 : (text3.StartsWith("chara_chips_", StringComparison.OrdinalIgnoreCase) ? 3 : (-1)))) : 0);
					if (num >= 0)
					{
						list.Add((num, entry));
					}
				}
			}
			if (list.Count == 0)
			{
				return null;
			}
			using Stream stream = list.OrderBy(((int Rank, ZipArchiveEntry Entry) f) => f.Rank).First().Item2.Open();
			using MemoryStream memoryStream = new MemoryStream();
			stream.CopyTo(memoryStream);
			return memoryStream.ToArray();
		}
		catch (Exception ex) when ((ex is IOException || ex is InvalidDataException || ex is UnauthorizedAccessException) ? true : false)
		{
			return null;
		}
	}
}
