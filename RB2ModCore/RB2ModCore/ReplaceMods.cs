using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Text;
using System.Text.RegularExpressions;
using SharpCompress.Archives;

namespace RB2ModCore;

public static class ReplaceMods
{
	private const string ManifestHeader = "# Written by the Raging Blast 2 Mod Manager: these are PS3 model files, the game converts them.";

	public static string Root(GameInstall game)
	{
		return game.WorkingFolders;
	}

	public static string DisabledRoot(GameInstall game)
	{
		return Path.Combine(game.Modloader, "ModManager", "Disabled", "Characters");
	}

	public static string RemovedRoot(GameInstall game)
	{
		return Path.Combine(game.Modloader, "ModManager", "Removed");
	}

	public static string PreviewsRoot(GameInstall game)
	{
		return Path.Combine(game.Modloader, "ModManager", "Previews");
	}

	public static bool Exists(GameInstall game, string name)
	{
		if (!Directory.Exists(Path.Combine(Root(game), name)))
		{
			return Directory.Exists(Path.Combine(DisabledRoot(game), name));
		}
		return true;
	}

	public static bool IsAsset(string name)
	{
		if (!name.EndsWith(".zpak", StringComparison.OrdinalIgnoreCase))
		{
			return name.EndsWith(".pak", StringComparison.OrdinalIgnoreCase);
		}
		return true;
	}

	public static bool IsRawPs3(string name)
	{
		if (!name.EndsWith(".spr", StringComparison.OrdinalIgnoreCase) && !name.EndsWith(".ioram", StringComparison.OrdinalIgnoreCase))
		{
			return name.EndsWith(".vram", StringComparison.OrdinalIgnoreCase);
		}
		return true;
	}

	public static bool HasAssets(IEnumerable<string> paths)
	{
		return paths.Any((string p) => IsAsset(p) && SkipReason(p.Replace('\\', '/')) == null);
	}

	public static string Key(string fileName)
	{
		string text = Regex.Replace(NormalName(fileName), "^\\d{6}__", "");
		text = text.ToLowerInvariant();
		string[] array = new string[3] { "_ps3_", "_x360_", "_pc_" };
		foreach (string oldValue in array)
		{
			text = text.Replace(oldValue, "_");
		}
		return text;
	}

	public static string NormalName(string fileName)
	{
		return Regex.Replace(Regex.Replace(Regex.Replace(fileName, "_(PS3|X360|PC)-([isv])(\\.z?pak)$", "_$1_$2$3", RegexOptions.IgnoreCase), "\\s+-\\s+(Copia|Copy|Cópia)(\\s*\\(\\d+\\))?(\\.z?pak)$", "$3", RegexOptions.IgnoreCase), "^(\\d{3}_[a-z]+_\\d)_\\d(_\\d+p_)", "$1$2", RegexOptions.IgnoreCase);
	}

	public static string Describe(IEnumerable<string> keys)
	{
		List<string> list = new List<string>();
		foreach (string item2 in keys.Distinct())
		{
			Match match = Regex.Match(item2, "^(\\d{3}_[a-z0-9]+(?:_\\d+)?)_(\\d)p(?:_d)?(?:_[isv])?\\.z?pak$");
			string item = (match.Success ? (match.Groups[1].Value + " costume " + match.Groups[2].Value) : Path.GetFileNameWithoutExtension(item2));
			if (!list.Contains(item))
			{
				list.Add(item);
			}
		}
		return string.Join(", ", list);
	}

	public static string? SkipReason(string relative)
	{
		string text = relative.Split('/')[^1];
		string text2 = relative.ToLowerInvariant();
		if (text.Equals("DB_SAVE", StringComparison.OrdinalIgnoreCase) || text2.Contains("savedata/"))
		{
			return relative + ": a save file (your save is never replaced)";
		}
		if (text2.StartsWith("assets/") || text2.Contains("/assets/"))
		{
			return relative + ": one of the game's own files (never replaced)";
		}
		if (Enumerable.Contains(Rb2ModFile.Refused, Path.GetExtension(text).ToLowerInvariant()))
		{
			return relative + ": a program";
		}
		if (text.Equals("EBOOT.BIN", StringComparison.OrdinalIgnoreCase) || text.EndsWith(".self", StringComparison.OrdinalIgnoreCase) || text.EndsWith(".sprx", StringComparison.OrdinalIgnoreCase))
		{
			return relative + ": a patch of the PS3 game's program, which the PC port can't use";
		}
		if (IsRawPs3(text))
		{
			return relative + ": an old PS3 file the PC port can't load";
		}
		if (text.EndsWith(".afs", StringComparison.OrdinalIgnoreCase))
		{
			return relative + ": a sound pack the Mod Manager can't place";
		}
		return null;
	}

	public static ReplaceScan Scan(string root, string fallbackName, bool prefixGeneric = false)
	{
		List<string> list = new List<string>();
		Dictionary<string, List<(string, string)>> dictionary = new Dictionary<string, List<(string, string)>>(StringComparer.OrdinalIgnoreCase);
		List<(string, string)> value2;
		foreach (string item in Directory.EnumerateFiles(root, "*", SearchOption.AllDirectories).Order(StringComparer.OrdinalIgnoreCase))
		{
			string text = Path.GetRelativePath(root, item).Replace('\\', '/');
			string text2 = SkipReason(text);
			if (text2 != null)
			{
				list.Add(text2);
			}
			else if (IsAsset(text))
			{
				string text3 = (text.Contains('/') ? text.Substring(0, text.LastIndexOf('/')) : "");
				string text4 = NormalName(text.Split('/')[^1]);
				Match match = Regex.Match(text3, "^(.*?)/?CharacterSelect/Archives$", RegexOptions.IgnoreCase);
				if (match.Success)
				{
					text3 = match.Groups[1].Value;
					text4 = "CharacterSelect/Archives/" + text4;
				}
				List<(string, string)> list3;
				if (!dictionary.TryGetValue(text3, out var value))
				{
					value2 = (dictionary[text3] = new List<(string, string)>());
					list3 = value2;
				}
				else
				{
					list3 = value;
				}
				list3.Add((item, text4));
			}
		}
		List<ReplaceUnit> list4 = new List<ReplaceUnit>();
		foreach (KeyValuePair<string, List<(string, string)>> item2 in dictionary.OrderBy((KeyValuePair<string, List<(string Source, string Target)>> g) => g.Key, StringComparer.OrdinalIgnoreCase))
		{
			item2.Deconstruct(out var key, out value2);
			string input = key;
			List<(string, string)> list5 = value2;
			string text5 = Regex.Replace(input, "^(Modloader/)?Characters/?", "", RegexOptions.IgnoreCase).Trim('/');
			string text6 = ((text5.Length == 0) ? fallbackName : string.Join(" - ", text5.Split('/')));
			if (prefixGeneric && text5.Length > 0 && IsGenericName(text5.Split('/')[0]))
			{
				text6 = fallbackName + " - " + text6;
			}
			list4.Add(new ReplaceUnit(FolderName(text6), list5, list5.Select(((string Source, string Target) f) => Key(f.Target.Split('/')[^1])).Distinct().ToList()));
		}
		return new ReplaceScan(list4, list);
	}

	public static bool IsGenericName(string name)
	{
		return Regex.IsMatch(name.Trim(), "^(base|normal|default|main|ssj|ssg|ssb|super\\s*saiyan|form\\b|costume\\b|colou?r\\b|with\\b|without\\b|v\\d|\\d)", RegexOptions.IgnoreCase);
	}

	public static string LocalFolderName(GameInstall game, string folder)
	{
		string path = Path.GetFullPath(folder).TrimEnd(new char[2] { '\\', '/' });
		string fileName = Path.GetFileName(path);
		string fileName2 = Path.GetFileName(Path.GetDirectoryName(path) ?? "");
		bool flag = IsGenericName(fileName);
		string text = FolderName(fileName);
		if ((flag || Exists(game, text)) && fileName2.Length > 0)
		{
			text = FolderName(fileName2 + " - " + fileName);
		}
		return text;
	}

	public static string FolderName(string name)
	{
		name = string.Concat(name.Select((char c) => (!Enumerable.Contains(Path.GetInvalidFileNameChars(), c)) ? c : ' ')).Trim().TrimEnd('.');
		name = Regex.Replace(name, "\\s+", " ");
		if (name.Length == 0)
		{
			name = "Replacement";
		}
		if (Regex.IsMatch(name, "^\\d{3}_"))
		{
			name = "Mod " + name;
		}
		if (name.Length <= 80)
		{
			return name;
		}
		return name.Substring(0, 80).Trim();
	}

	public static void ExtractAll(string archivePath, string folder)
	{
		Directory.CreateDirectory(folder);
		string value = Path.GetFullPath(folder) + Path.DirectorySeparatorChar;
		long num = 0L;
		using IArchive archive = ArchiveFactory.OpenArchive(archivePath);
		foreach (IArchiveEntry item in archive.Entries.Where((IArchiveEntry e) => !e.IsDirectory && e.Key != null))
		{
			string text = item.Key.Replace('\\', '/').TrimStart('/');
			if (text.Split('/').Any((string p) => p == "..") || text.Contains(':'))
			{
				continue;
			}
			string fullPath = Path.GetFullPath(Path.Combine(folder, text));
			if (!fullPath.StartsWith(value, StringComparison.OrdinalIgnoreCase))
			{
				continue;
			}
			num += item.Size;
			if (num > 8589934592L)
			{
				throw new InvalidDataException("The download is larger than 8 GB.");
			}
			Directory.CreateDirectory(Path.GetDirectoryName(fullPath));
			using Stream stream = item.OpenEntryStream();
			using FileStream destination = File.Create(fullPath);
			stream.CopyTo(destination);
		}
	}

	public static List<ReplaceMod> Installed(GameInstall game)
	{
		List<ReplaceMod> list = new List<ReplaceMod>();
		Read(Root(game), enabled: true);
		Read(DisabledRoot(game), enabled: false);
		return list;
		void Read(string root, bool enabled)
		{
			if (!Directory.Exists(root))
			{
				return;
			}
			foreach (string item in Directory.EnumerateDirectories(root).Order(StringComparer.OrdinalIgnoreCase))
			{
				if (!File.Exists(Path.Combine(item, "character.json")))
				{
					string path = Path.Combine(item, "mod.toml");
					if ((!File.Exists(path) || Regex.IsMatch(File.ReadAllText(path), "(?m)^\\s*kind\\s*=\\s*\"override\"")) && !new DirectoryInfo(item).Attributes.HasFlag(FileAttributes.ReparsePoint))
					{
						List<string> keys = (from f in Directory.EnumerateFiles(item, "*", SearchOption.AllDirectories)
							where IsAsset(f)
							select Key(Path.GetFileName(f))).Distinct().ToList();
						list.Add(new ReplaceMod(item, Path.GetFileName(item), enabled, keys));
					}
				}
			}
		}
	}

	public static Dictionary<string, List<(ReplaceMod Other, List<string> Keys)>> Clashes(IEnumerable<ReplaceMod> mods)
	{
		List<ReplaceMod> list = mods.Where((ReplaceMod m) => m.Enabled).ToList();
		Dictionary<string, List<(ReplaceMod, List<string>)>> dictionary = new Dictionary<string, List<(ReplaceMod, List<string>)>>(StringComparer.OrdinalIgnoreCase);
		foreach (ReplaceMod mod in list)
		{
			foreach (ReplaceMod item in list.Where((ReplaceMod o) => o != mod))
			{
				List<string> list2 = mod.Keys.Intersect(item.Keys).ToList();
				if (list2 != null && list2.Count > 0)
				{
					List<(ReplaceMod, List<string>)> list5;
					if (!dictionary.TryGetValue(mod.Path, out var value))
					{
						List<(ReplaceMod, List<string>)> list3 = (dictionary[mod.Path] = new List<(ReplaceMod, List<string>)>());
						list5 = list3;
					}
					else
					{
						list5 = value;
					}
					list5.Add((item, list2));
				}
			}
		}
		return dictionary;
	}

	public static string Install(GameInstall game, ReplaceUnit unit)
	{
		string text = Path.Combine(Root(game), unit.Name);
		string[] array = new string[2]
		{
			text,
			Path.Combine(DisabledRoot(game), unit.Name)
		};
		foreach (string text2 in array)
		{
			if (Directory.Exists(text2))
			{
				MoveAside(game, text2);
			}
		}
		string text3 = text + ".installing";
		if (Directory.Exists(text3))
		{
			Directory.Delete(text3, recursive: true);
		}
		foreach (var file in unit.Files)
		{
			string item = file.Source;
			string item2 = file.Target;
			string text4 = Path.Combine(text3, item2.Replace('/', Path.DirectorySeparatorChar));
			Directory.CreateDirectory(Path.GetDirectoryName(text4));
			File.Copy(item, text4, overwrite: true);
		}
		WritePs3Manifest(text3, unit.Name);
		Directory.Move(text3, text);
		return text;
	}

	private static bool IsPs3Name(string name)
	{
		if (!name.Contains("_ps3_", StringComparison.OrdinalIgnoreCase))
		{
			return name.Contains("_ps3.", StringComparison.OrdinalIgnoreCase);
		}
		return true;
	}

	private static char? ContentMarker(string path)
	{
		byte[] array = new byte[65536];
		int count;
		using (FileStream fileStream = File.OpenRead(path))
		{
			count = fileStream.ReadAtLeast(array, array.Length, throwOnEndOfStream: false);
		}
		string text = Encoding.Latin1.GetString(array, 0, count).ToLowerInvariant();
		bool flag = text.Contains("_x360_") || text.Contains("_x360.");
		bool flag2 = text.Contains("_ps3_") || text.Contains("_ps3.");
		if (!flag || flag2)
		{
			if (!flag2 || flag)
			{
				if (!flag)
				{
					return null;
				}
				return '?';
			}
			return 'P';
		}
		return 'X';
	}

	public static bool WritePs3Manifest(string folder, string name)
	{
		string path = Path.Combine(folder, "mod.toml");
		if (File.Exists(path))
		{
			string text = File.ReadAllText(path);
			if (text.StartsWith("# Written by the Raging Blast 2 Mod Manager: these are PS3 model files, the game converts them.") && text.Contains("content_root"))
			{
				File.Delete(path);
			}
		}
		if (File.Exists(path) || File.Exists(Path.Combine(folder, "character.json")))
		{
			return false;
		}
		List<(string, char?)> list = (from f in Directory.EnumerateFiles(folder, "*", SearchOption.AllDirectories).Where(IsAsset)
			select (Name: Path.GetFileName(f), Marker: ContentMarker(f))).ToList();
		if (list.Count == 0 || list.All(((string Name, char? Marker) a) =>
		{
			char? item = a.Marker;
			return item.HasValue;
		}))
		{
			return false;
		}
		if (!list.All(((string Name, char? Marker) a) =>
		{
			if (a.Marker != 'P')
			{
				char? item = a.Marker;
				if (!item.HasValue)
				{
					return IsPs3Name(a.Name);
				}
				return false;
			}
			return true;
		}))
		{
			return false;
		}
		string text2 = Regex.Replace(name.ToLowerInvariant(), "[^a-z0-9]+", "-").Trim('-');
		_003C_003Ey__InlineArray7<string> buffer = default;
		buffer[0] = "# Written by the Raging Blast 2 Mod Manager: these are PS3 model files, the game converts them.";
		buffer[1] = "schema_version = 1";
		buffer[2] = "id = \"replace." + ((text2.Length == 0) ? "mod" : text2) + "\"";
		buffer[3] = "name = \"" + name.Replace("\\", "\\\\").Replace("\"", "\\\"") + "\"";
		buffer[4] = "kind = \"override\"";
		buffer[5] = "platform = \"ps3\"";
		buffer[6] = "";
		string contents = string.Join("\n", (ReadOnlySpan<string?>)buffer);
		File.WriteAllText(Path.Combine(folder, "mod.toml"), contents, new UTF8Encoding(encoderShouldEmitUTF8Identifier: false));
		return true;
	}

	public static int RepairPs3Manifests(GameInstall game)
	{
		int num = 0;
		string[] array = new string[2]
		{
			Root(game),
			DisabledRoot(game)
		};
		foreach (string path in array)
		{
			if (!Directory.Exists(path))
			{
				continue;
			}
			foreach (string item in Directory.EnumerateDirectories(path))
			{
				string fileName = Path.GetFileName(item);
				if (Regex.IsMatch(fileName, "^\\d{3}_") || new DirectoryInfo(item).Attributes.HasFlag(FileAttributes.ReparsePoint))
				{
					continue;
				}
				try
				{
					if (WritePs3Manifest(item, fileName))
					{
						num++;
					}
				}
				catch (Exception ex) when ((ex is IOException || ex is UnauthorizedAccessException) ? true : false)
				{
				}
			}
		}
		return num;
	}

	public static string SetEnabled(GameInstall game, ReplaceMod mod, bool enabled)
	{
		string text = Path.Combine(enabled ? Root(game) : DisabledRoot(game), mod.Name);
		if (string.Equals(Path.GetFullPath(text), Path.GetFullPath(mod.Path), StringComparison.OrdinalIgnoreCase))
		{
			return text;
		}
		Directory.CreateDirectory(Path.GetDirectoryName(text));
		if (Directory.Exists(text))
		{
			MoveAside(game, text);
		}
		Directory.Move(mod.Path, text);
		return text;
	}

	public static string Remove(GameInstall game, ReplaceMod mod)
	{
		return MoveAside(game, mod.Path);
	}

	private static string MoveAside(GameInstall game, string folder)
	{
		Directory.CreateDirectory(RemovedRoot(game));
		string text = Path.Combine(RemovedRoot(game), $"{Path.GetFileName(folder)}_{DateTime.Now:yyyyMMdd_HHmmss}");
		int num = 2;
		while (Directory.Exists(text))
		{
			text = Path.Combine(RemovedRoot(game), $"{Path.GetFileName(folder)}_{DateTime.Now:yyyyMMdd_HHmmss}_{num}");
			num++;
		}
		Directory.Move(folder, text);
		return text;
	}

	public static string? Preview(GameInstall game, string name)
	{
		string text = Path.Combine(PreviewsRoot(game), FolderName(name) + ".jpg");
		if (!File.Exists(text))
		{
			return null;
		}
		return text;
	}

	public static void SavePreview(GameInstall game, string name, byte[] image)
	{
		Directory.CreateDirectory(PreviewsRoot(game));
		File.WriteAllBytes(Path.Combine(PreviewsRoot(game), FolderName(name) + ".jpg"), image);
	}
}
