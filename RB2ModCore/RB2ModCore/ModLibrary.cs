using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Text.Json;
using System.Text.Json.Nodes;
using System.Text.RegularExpressions;

namespace RB2ModCore;

public sealed class ModLibrary
{
	public required GameInstall Game { get; init; }

	public List<InstalledMod> Mods { get; } = new List<InstalledMod>();

	public List<InstalledMod> GameRoster { get; } = new List<InstalledMod>();

	public static ModLibrary Scan(GameInstall game)
	{
		ModLibrary library = new ModLibrary
		{
			Game = game
		};
		Packages(game.Modloader, enabled: true);
		Packages(game.Mods, enabled: true);
		Packages(game.Disabled, enabled: false);
		foreach (var (path, packageInfo) in Folders(game.WorkingFolders))
		{
			library.Mods.Add(new InstalledMod
			{
				Path = path,
				Source = ModSource.WorkingFolder,
				Enabled = true,
				Info = new ModInfo(path, packageInfo.Name, "", "", "A working folder (Modloader\\Characters): the Raging Blast Engine edits it.", "", new _003C_003Ez__ReadOnlySingleElementList<PackageInfo>(packageInfo), null)
			});
		}
		foreach (ReplaceMod item in ReplaceMods.Installed(game))
		{
			string preview = ReplaceMods.Preview(game, item.Name);
			library.Mods.Add(new InstalledMod
			{
				Path = item.Path,
				Source = ModSource.Replace,
				Enabled = item.Enabled,
				Replacement = item,
				Info = new ModInfo(item.Path, item.Name, "", "", "", "", [new PackageInfo("replace", item.Name, -1, item.Name, RetailEdit: false, Array.Empty<FormInfo>())], (preview != null) ? File.ReadAllBytes(preview) : null)
			});
		}
		foreach (var (path3, packageInfo2) in Folders(game.Rb1Roster))
		{
			library.GameRoster.Add(new InstalledMod
			{
				Path = path3,
				Source = ModSource.Game,
				Enabled = true,
				Info = new ModInfo(path3, packageInfo2.Name, "Raging Blast 2 PC", "", "", "", new _003C_003Ez__ReadOnlySingleElementList<PackageInfo>(packageInfo2), null)
			});
		}
		return library;
		void Packages(string folder, bool enabled)
		{
			if (!Directory.Exists(folder))
			{
				return;
			}
			foreach (string item2 in Directory.EnumerateFiles(folder, "*.rb2mod").Order(StringComparer.OrdinalIgnoreCase))
			{
				try
				{
					library.Mods.Add(new InstalledMod
					{
						Path = item2,
						Source = ModSource.Package,
						Enabled = enabled,
						Info = Rb2ModFile.Read(item2)
					});
				}
				catch (Exception ex) when ((ex is InvalidDataException || ex is IOException || ex is UnauthorizedAccessException || ex is JsonException) ? true : false)
				{
					library.Mods.Add(new InstalledMod
					{
						Path = item2,
						Source = ModSource.Package,
						Enabled = enabled,
						Error = ex.Message
					});
				}
			}
		}
	}

	private static IEnumerable<(string Folder, PackageInfo Package)> Folders(string root)
	{
		if (!Directory.Exists(root))
		{
			yield break;
		}
		foreach (string item in Directory.EnumerateDirectories(root).Order(StringComparer.OrdinalIgnoreCase))
		{
			string fileName = Path.GetFileName(item);
			string path = Path.Combine(item, "character.json");
			if (fileName.Length < 4 || !char.IsAsciiDigit(fileName[0]))
			{
				continue;
			}
			if (!File.Exists(path))
			{
				string path2 = Path.Combine(item, "mod.toml");
				if (!File.Exists(path2) || !int.TryParse(fileName.Substring(0, 3), out var result))
				{
					continue;
				}
				string input = File.ReadAllText(path2);
				Match match = Regex.Match(input, "(?m)^\\s*requested_id\\s*=\\s*(\\d+)");
				Match match2 = Regex.Match(input, "(?m)^\\s*name\\s*=\\s*\"([^\"]*)\"");
				int num = (match.Success ? int.Parse(match.Groups[1].Value) : result);
				List<FormInfo> list = new List<FormInfo>
				{
					new FormInfo(num, match2.Success ? match2.Groups[1].Value : fileName, -1, Array.Empty<int>())
				};
				string path3 = Path.Combine(item, "Forms");
				if (Directory.Exists(path3))
				{
					foreach (string item2 in Directory.EnumerateDirectories(path3).Order(StringComparer.OrdinalIgnoreCase))
					{
						string fileName2 = Path.GetFileName(item2);
						if (fileName2 != null && fileName2.Length > 3 && int.TryParse(fileName2.Substring(0, 3), out var result2) && result2 != num)
						{
							list.Add(new FormInfo(result2, fileName2, -1, Array.Empty<int>()));
						}
					}
				}
				yield return (Folder: item, Package: new PackageInfo("character", fileName, num, list[0].Name, RetailEdit: false, list));
			}
			else
			{
				JsonObject jsonObject;
				try
				{
					string json = File.ReadAllText(path);
					JsonDocumentOptions lenient = Rb2ModFile.Lenient;
					jsonObject = JsonNode.Parse(json, null, lenient) as JsonObject;
				}
				catch (Exception ex) when ((ex is IOException || ex is JsonException) ? true : false)
				{
					continue;
				}
				if (jsonObject != null)
				{
					int id = Rb2ModFile.Int(jsonObject["id"]) ?? int.Parse(fileName.Substring(0, 3));
					yield return (Folder: item, Package: new PackageInfo("character", fileName, id, Rb2ModFile.Text(jsonObject["name"]) ?? fileName, RetailEdit: false, Rb2ModFile.Forms(jsonObject, id)));
				}
			}
		}
	}
}
