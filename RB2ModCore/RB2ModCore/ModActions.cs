using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.IO.Compression;
using System.Linq;
using System.Text;
using System.Text.Encodings.Web;
using System.Text.Json;
using System.Text.Json.Nodes;
using System.Text.RegularExpressions;
using Microsoft.VisualBasic.FileIO;

namespace RB2ModCore;

public static class ModActions
{
	private static void NotWhileRunning(GameInstall game)
	{
		if (game.GameRunning())
		{
			throw new InvalidOperationException("Close the game first: it is using the mods.");
		}
	}

	public static List<InstallStep> Plan(ModLibrary library, ModInfo info, IReadOnlyCollection<InstalledMod>? replacing = null)
	{
		if (NativeGame.Program(library.Game.Root) != null && Rb2ModFile.IsSealed(info.Path))
		{
			throw new InvalidDataException("This mod is protected by its author. Only the original port can open it.");
		}
		List<InstalledMod> list = library.Mods.Where((InstalledMod m) => m.Source == ModSource.Package && m.Path.EndsWith(Path.DirectorySeparatorChar + info.FileName, StringComparison.OrdinalIgnoreCase)).Concat(replacing ?? Array.Empty<InstalledMod>()).Distinct()
			.ToList();
		HashSet<int> hashSet = CharacterIds.Used(library, list);
		List<InstallStep> list2 = new List<InstallStep>();
		foreach (PackageInfo item in info.Packages.Where((PackageInfo p) => p.Kind == "character"))
		{
			List<int> list3 = item.Forms.Select((FormInfo f) => f.Id).ToList();
			if (item.RetailEdit || !list3.Any(hashSet.Contains))
			{
				int id = item.Id;
				string note;
				if (item.RetailEdit)
				{
					note = "changes one of the game's characters";
				}
				else
				{
					note = ((list.Count > 0) ? "updates the installed one" : "its own ID is free");
				}
				list2.Add(new InstallStep(item, id, note));
				foreach (int item2 in list3)
				{
					hashSet.Add(item2);
				}
				continue;
			}
			int num = CharacterIds.FreeStart(hashSet, item);
			list2.Add(new InstallStep(item, num, $"ID {item.Id} is taken: goes to {num}"));
			foreach (int item3 in CharacterIds.Shifted(item, num))
			{
				hashSet.Add(item3);
			}
		}
		return list2;
	}

	public static List<string> Install(ModLibrary library, string file, IReadOnlyList<InstallStep> steps)
	{
		string installed;
		return Install(library, file, steps, out installed);
	}

	public static List<string> Install(ModLibrary library, string file, IReadOnlyList<InstallStep> steps, out string installed)
	{
		GameInstall game = library.Game;
		NotWhileRunning(game);
		ModInfo info = Rb2ModFile.Read(file);
		Directory.CreateDirectory(game.Mods);
		string text = Path.Combine(game.Mods, info.FileName);
		List<string> list = new List<string>();
		string text2 = text + ".tmp";
		File.Copy(file, text2, overwrite: true);
		foreach (InstalledMod item in library.Mods.Where((InstalledMod m) => m.Source == ModSource.Package && string.Equals(Path.GetFileName(m.Path), info.FileName, StringComparison.OrdinalIgnoreCase) && File.Exists(m.Path)))
		{
			MoveAside(game, item.Path);
			list.Add("The installed " + info.FileName + " was kept in Mods\\Removed.");
		}
		File.Move(text2, text, overwrite: true);
		string text3 = text;
		foreach (InstallStep item2 in steps.Where((InstallStep s) => s.Moves))
		{
			text3 = ChangeId(game, text3, item2.Package.Folder, item2.TargetId, keepOld: false);
			list.Add($"{item2.Package.Name}: ID {item2.Package.Id} was taken, installed as {item2.TargetId}.");
		}
		list.Insert(0, info.Name + " installed.");
		installed = text3;
		return list;
	}

	public static string SetEnabled(GameInstall game, InstalledMod mod, bool enabled)
	{
		if (mod.Source != ModSource.Package)
		{
			throw new InvalidOperationException("Only .rb2mod files are turned on and off here.");
		}
		NotWhileRunning(game);
		string text = (enabled ? game.Mods : game.Disabled);
		Directory.CreateDirectory(text);
		string text2 = Path.Combine(text, Path.GetFileName(mod.Path));
		if (string.Equals(text2, mod.Path, StringComparison.OrdinalIgnoreCase))
		{
			return text2;
		}
		if (File.Exists(text2))
		{
			MoveAside(game, text2);
		}
		File.Move(mod.Path, text2);
		return text2;
	}

	public static string Remove(GameInstall game, InstalledMod mod)
	{
		if (mod.Source != ModSource.Package)
		{
			throw new InvalidOperationException("Only .rb2mod files are removed here.");
		}
		NotWhileRunning(game);
		return MoveAside(game, mod.Path);
	}

	public static void Delete(GameInstall game, InstalledMod mod)
	{
		NotWhileRunning(game);
		switch (mod.Source)
		{
		case ModSource.Package:
			FileSystem.DeleteFile(mod.Path, UIOption.OnlyErrorDialogs, RecycleOption.SendToRecycleBin);
			return;
		case ModSource.Replace:
		{
			ReplaceMod replacement = mod.Replacement;
			if ((object)replacement != null)
			{
				FileSystem.DeleteDirectory(replacement.Path, UIOption.OnlyErrorDialogs, RecycleOption.SendToRecycleBin);
				return;
			}
			break;
		}
		}
		throw new InvalidOperationException("Engine working folders are changed in the Raging Blast Engine.");
	}

	private static string MoveAside(GameInstall game, string file)
	{
		Directory.CreateDirectory(game.Removed);
		string fileNameWithoutExtension = Path.GetFileNameWithoutExtension(file);
		string text = Path.Combine(game.Removed, $"{fileNameWithoutExtension}_{DateTime.Now:yyyyMMdd_HHmmss}{Path.GetExtension(file)}");
		int num = 2;
		while (File.Exists(text))
		{
			text = Path.Combine(game.Removed, $"{fileNameWithoutExtension}_{DateTime.Now:yyyyMMdd_HHmmss}_{num}{Path.GetExtension(file)}");
			num++;
		}
		File.Move(file, text);
		return text;
	}

	public static List<string> Organize(GameInstall game, IReadOnlyList<IdMove> moves)
	{
		NotWhileRunning(game);
		Dictionary<string, string> dictionary = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase);
		List<string> list = new List<string>();
		foreach (IdMove move in moves)
		{
			string path = (dictionary.TryGetValue(move.Mod.Path, out var value) ? value : move.Mod.Path);
			dictionary[move.Mod.Path] = ChangeId(game, path, move.Package.Folder, move.To);
			list.Add($"{move.Package.Name}: {CharacterIds.Span(move.Package)} → {move.To}");
		}
		return list;
	}

	public static string ChangeId(GameInstall game, string path, string folder, int to, bool keepOld = true)
	{
		NotWhileRunning(game);
		if (Rb2ModFile.IsSealed(path))
		{
			throw new InvalidOperationException("This mod is protected (sealed by its author); open it in the Raging Blast Engine to change its ID.");
		}
		PackageInfo packageInfo = Rb2ModFile.Read(path).Packages.FirstOrDefault((PackageInfo p) => p.Kind == "character" && p.Folder == folder) ?? throw new InvalidOperationException("The mod has no character " + folder + ".");
		if (packageInfo.RetailEdit)
		{
			throw new InvalidOperationException(packageInfo.Name + " changes one of the game's characters: its ID is the game's.");
		}
		if (to == packageInfo.Id)
		{
			return path;
		}
		string text = $"{to:000}{folder.Substring(3)}";
		string text2 = Path.Combine(game.Mods, ".work", Guid.NewGuid().ToString("N"));
		try
		{
			using (ZipArchive zipArchive = ZipFile.OpenRead(path))
			{
				Rb2ModFile.Check(zipArchive);
				string value = Path.GetFullPath(text2) + Path.DirectorySeparatorChar;
				foreach (ZipArchiveEntry entry in zipArchive.Entries)
				{
					if (!entry.FullName.EndsWith('/'))
					{
						string fullPath = Path.GetFullPath(Path.Combine(text2, entry.FullName.Replace('\\', '/')));
						if (!fullPath.StartsWith(value, StringComparison.OrdinalIgnoreCase))
						{
							throw new InvalidDataException("Unsafe path in the mod: " + entry.FullName);
						}
						Directory.CreateDirectory(Path.GetDirectoryName(fullPath));
						entry.ExtractToFile(fullPath, overwrite: true);
					}
				}
			}
			string text3 = Path.Combine(text2, "Characters", folder);
			Renumber(text3, packageInfo.Id, to);
			Directory.Move(text3, Path.Combine(text2, "Characters", text));
			string path2 = Path.Combine(text2, "rb2mod.json");
			string json = File.ReadAllText(path2);
			JsonDocumentOptions lenient = Rb2ModFile.Lenient;
			JsonObject jsonObject = (JsonNode.Parse(json, null, lenient) as JsonObject) ?? throw new InvalidDataException("rb2mod.json is not an object.");
			foreach (JsonObject item in ((jsonObject["packages"] as JsonArray) ?? new JsonArray()).OfType<JsonObject>())
			{
				if (Rb2ModFile.Text(item["folder"]) == folder)
				{
					item["folder"] = text;
					item["id"] = to;
				}
			}
			File.WriteAllText(path2, jsonObject.ToJsonString(new JsonSerializerOptions
			{
				WriteIndented = true,
				Encoder = JavaScriptEncoder.UnsafeRelaxedJsonEscaping
			}), new UTF8Encoding(encoderShouldEmitUTF8Identifier: false));
			string directoryName = Path.GetDirectoryName(path);
			string fileNameWithoutExtension = Path.GetFileNameWithoutExtension(path);
			string text4 = ((fileNameWithoutExtension == folder) ? text : fileNameWithoutExtension);
			string text5 = Path.Combine(directoryName, text4 + ".rb2mod");
			int num = 2;
			while (Taken(Path.GetFileName(text5)))
			{
				text5 = Path.Combine(directoryName, $"{text4}_{num}{".rb2mod"}");
				num++;
			}
			string text6 = text5 + ".tmp";
			if (File.Exists(text6))
			{
				File.Delete(text6);
			}
			using (ZipArchive destination = ZipFile.Open(text6, ZipArchiveMode.Create))
			{
				foreach (string item2 in Directory.EnumerateFiles(text2, "*", System.IO.SearchOption.AllDirectories).Order(StringComparer.Ordinal))
				{
					string entryName = Path.GetRelativePath(text2, item2).Replace('\\', '/');
					CompressionLevel compressionLevel = (Enumerable.Contains(Rb2ModFile.Stored, Path.GetExtension(item2).ToLowerInvariant()) ? CompressionLevel.NoCompression : CompressionLevel.Optimal);
					destination.CreateEntryFromFile(item2, entryName, compressionLevel);
				}
			}
			if (keepOld)
			{
				MoveAside(game, path);
			}
			else
			{
				File.Delete(path);
			}
			File.Move(text6, text5);
			return text5;
		}
		finally
		{
			try
			{
				if (Directory.Exists(text2))
				{
					Directory.Delete(text2, recursive: true);
				}
			}
			catch (IOException)
			{
			}
			catch (UnauthorizedAccessException)
			{
			}
			try
			{
				string path3 = Path.Combine(game.Mods, ".work");
				if (Directory.Exists(path3) && !Directory.EnumerateFileSystemEntries(path3).Any())
				{
					Directory.Delete(path3);
				}
			}
			catch (IOException)
			{
			}
		}
		bool Taken(string name)
		{
			if (!string.Equals(name, Path.GetFileName(path), StringComparison.OrdinalIgnoreCase))
			{
				return new string[3] { game.Modloader, game.Mods, game.Disabled }.Any((string d) => File.Exists(Path.Combine(d, name)));
			}
			return false;
		}
	}

	public static void Renumber(string folder, int from, int to)
	{
		int delta = to - from;
		Dictionary<int, int> map = new Dictionary<int, int>();
		Dictionary<int, int> presentation = new Dictionary<int, int>();
		string path = Path.Combine(folder, "character.json");
		string json = File.ReadAllText(path);
		JsonDocumentOptions lenient = Rb2ModFile.Lenient;
		JsonObject jsonObject = (JsonNode.Parse(json, null, lenient) as JsonObject) ?? throw new InvalidDataException("character.json is not an object");
		jsonObject["id"] = Shift(from);
		foreach (JsonObject item in ((jsonObject["forms"] as JsonArray) ?? new JsonArray()).OfType<JsonObject>())
		{
			int? num = Rb2ModFile.Int(item["id"]);
			if (num.HasValue)
			{
				int valueOrDefault = num.GetValueOrDefault();
				item["id"] = Shift(valueOrDefault);
			}
			num = Rb2ModFile.Int(item["presentation_id"]);
			if (!num.HasValue)
			{
				continue;
			}
			int valueOrDefault2 = num.GetValueOrDefault();
			if (valueOrDefault2 >= 100)
			{
				int num2 = valueOrDefault2 + delta;
				if (num2 >= 101 && num2 <= 255)
				{
					presentation[valueOrDefault2] = valueOrDefault2 + delta;
					item["presentation_id"] = valueOrDefault2 + delta;
				}
			}
		}
		foreach (JsonObject item2 in ((jsonObject["forms"] as JsonArray) ?? new JsonArray()).OfType<JsonObject>())
		{
			foreach (JsonObject item3 in ((item2["transformer"]?["branches"] as JsonArray) ?? new JsonArray()).OfType<JsonObject>())
			{
				int? num = Rb2ModFile.Int(item3["destination_id"]);
				if (num.HasValue)
				{
					int valueOrDefault3 = num.GetValueOrDefault();
					if (map.TryGetValue(valueOrDefault3, out var value))
					{
						item3["destination_id"] = value;
					}
				}
			}
		}
		string input = jsonObject.ToJsonString(new JsonSerializerOptions
		{
			WriteIndented = true,
			Encoder = JavaScriptEncoder.UnsafeRelaxedJsonEscaping
		});
		input = Regex.Replace(input, "/(\\d{3})_", (Match m) => Moved(map, m, "/", "_"));
		File.WriteAllText(path, input, new UTF8Encoding(encoderShouldEmitUTF8Identifier: false));
		string path2 = Path.Combine(folder, "mod.toml");
		if (File.Exists(path2))
		{
			File.WriteAllText(path2, Regex.Replace(File.ReadAllText(path2), "(?m)^(\\s*requested_id\\s*=\\s*)\\d+", (Match m) => m.Groups[1].Value + to.ToString(CultureInfo.InvariantCulture)), new UTF8Encoding(encoderShouldEmitUTF8Identifier: false));
		}
		foreach (string item4 in Directory.EnumerateFiles(folder, "loadout_preset.json", System.IO.SearchOption.AllDirectories))
		{
			string input2 = File.ReadAllText(item4);
			input2 = Regex.Replace(input2, "_(\\d{3})(?=[._])", (Match m) => Moved(map, m, "_", ""));
			File.WriteAllText(item4, input2, new UTF8Encoding(encoderShouldEmitUTF8Identifier: false));
		}
		string text = folder.TrimEnd(Path.DirectorySeparatorChar) + ".renumbered";
		if (Directory.Exists(text))
		{
			Directory.Delete(text, recursive: true);
		}
		foreach (string item5 in Directory.EnumerateFiles(folder, "*", System.IO.SearchOption.AllDirectories).ToList())
		{
			string[] array = Path.GetRelativePath(folder, item5).Split(Path.DirectorySeparatorChar);
			string text2 = folder;
			string text3 = text;
			string[] array2 = array;
			foreach (string path3 in array2)
			{
				text2 = Path.Combine(text2, path3);
				text3 = Path.Combine(text3, Rename(text2));
			}
			Directory.CreateDirectory(Path.GetDirectoryName(text3));
			File.Move(item5, text3);
		}
		Directory.Delete(folder, recursive: true);
		Directory.Move(text, folder);
		string Rename(string text4)
		{
			string fileName = Path.GetFileName(text4);
			if (fileName.EndsWith(".xv2pack", StringComparison.OrdinalIgnoreCase))
			{
				return fileName;
			}
			char directorySeparatorChar = Path.DirectorySeparatorChar;
			bool image = text4.Contains($"{directorySeparatorChar}CharacterSelect{directorySeparatorChar}", StringComparison.OrdinalIgnoreCase) && !text4.Contains($"{directorySeparatorChar}Names{directorySeparatorChar}", StringComparison.OrdinalIgnoreCase);
			fileName = Regex.Replace(fileName, "^(\\d{3})_", (Match m) => Moved(map, m, "", "_"));
			fileName = Regex.Replace(fileName, "_(\\d{3})(?=[._])", (Match m) => Moved(image ? presentation : map, m, "_", ""));
			Match match = Regex.Match(fileName, "^Skill_(\\d{5,6})\\.txt$", RegexOptions.IgnoreCase);
			if (match != null && match.Success)
			{
				int num3 = int.Parse(match.Groups[1].Value, CultureInfo.InvariantCulture);
				if (map.TryGetValue(num3 / 100, out var value2))
				{
					fileName = $"Skill_{value2 * 100 + num3 % 100}.txt";
				}
			}
			return fileName;
		}
		int Shift(int id)
		{
			if (id < 100)
			{
				return id;
			}
			return map[id] = id + delta;
		}
	}

	private static string Moved(Dictionary<int, int> map, Match match, string before, string after)
	{
		if (!map.TryGetValue(int.Parse(match.Groups[1].Value, CultureInfo.InvariantCulture), out var value))
		{
			return match.Value;
		}
		return $"{before}{value:000}{after}";
	}
}
