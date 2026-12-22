using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Net.Http;
using System.Threading;
using System.Threading.Tasks;
using RB2ModCore;

namespace RB2ModManager;

public static class Cli
{
	public static int Run(string[] args)
	{
		try
		{
			if (args.Length >= 1 && args[0].StartsWith("gb-"))
			{
				return GameBanana(args).GetAwaiter().GetResult();
			}
			if (args.Length < 2)
			{
				return Usage();
			}
			GameInstall game = new GameInstall(args[1]);
			if (!game.Valid)
			{
				Console.Error.WriteLine("Not a game folder: " + game.Root);
				return 2;
			}
			ModLibrary library = ModLibrary.Scan(game);
			switch (args[0])
			{
			case "map":
				foreach (CharacterSlot item in CharacterIds.Map(library))
				{
					Console.WriteLine($"{CharacterIds.Span(item.Package),-9} {item.Package.Name,-32} {(item.FromGame ? "game" : item.Owner.Name)}");
					foreach (IdIssue issue in item.Issues)
					{
						Console.WriteLine($"          {issue.Level}: {issue.Text}");
					}
				}
				Console.WriteLine("Free: " + string.Join(", ", from r in CharacterIds.FreeRuns(CharacterIds.Used(library))
					select (r.Count == 1) ? $"{r.Start}" : $"{r.Start}-{r.Start + r.Count - 1}"));
				return 0;
			case "list":
				foreach (InstalledMod mod in library.Mods)
				{
					Console.WriteLine($"{(mod.Enabled ? "on " : "off")} {mod.Source,-13} {mod.Name}  [{string.Join(", ", mod.Packages.Select((PackageInfo p) => p.Kind + " " + p.Folder))}]{((mod.Error == null) ? "" : ("  ERROR " + mod.Error))}");
				}
				return 0;
			case "plan":
			case "install":
			{
				if (args.Length < 3)
				{
					break;
				}
				ModInfo info = Rb2ModFile.Read(args[2]);
				List<InstallStep> list4 = ModActions.Plan(library, info);
				foreach (InstallStep item2 in list4)
				{
					Console.WriteLine(item2.Package.Folder + ": " + item2.Note);
				}
				if (args[0] == "install")
				{
					foreach (string item3 in ModActions.Install(library, args[2], list4))
					{
						Console.WriteLine(item3);
					}
				}
				return 0;
			}
			case "replace-install":
			{
				if (args.Length < 3)
				{
					break;
				}
				bool flag = Directory.Exists(args[2]);
				string text = (flag ? Path.GetFullPath(args[2]) : Path.Combine(Path.GetTempPath(), "rb2mm_" + Guid.NewGuid().ToString("N").Substring(0, 8)));
				if (!flag)
				{
					ReplaceMods.ExtractAll(args[2], text);
				}
				ReplaceScan scan = ReplaceMods.Scan(text, flag ? ReplaceMods.LocalFolderName(game, text) : ReplaceMods.FolderName(Path.GetFileNameWithoutExtension(args[2])), flag);
				for (int num = 0; num < scan.Units.Count; num++)
				{
					Console.WriteLine($"  [{num}] {scan.Units[num].Name}: {scan.Units[num].Files.Count} files, replaces {scan.Units[num].Summary}");
				}
				foreach (string item4 in scan.Skipped)
				{
					Console.WriteLine("  left out: " + item4);
				}
				List<int> list2 = ((args.Length > 3) ? args[3].Split(',').Select(int.Parse).ToList() : new List<int>());
				if (list2.Count == 0)
				{
					int i;
					for (i = 0; i < scan.Units.Count; i++)
					{
						if (!list2.Any((int p) => scan.Units[p].Keys.Intersect(scan.Units[i].Keys).Any()))
						{
							list2.Add(i);
						}
					}
				}
				foreach (int item5 in list2)
				{
					Console.WriteLine("installed " + ReplaceMods.Install(game, scan.Units[item5]));
				}
				if (!flag)
				{
					Directory.Delete(text, recursive: true);
				}
				return 0;
			}
			case "updates":
			{
				GameBananaClient client = new GameBananaClient();
				List<ModUpdate> result = ModUpdates.Check(client, game, (GbInstall r) => (!(r.Kind == "replace")) ? library.Mods.Any((InstalledMod m) => Path.GetFileName(m.Path).Equals(r.File, StringComparison.OrdinalIgnoreCase)) : ReplaceMods.Exists(game, r.File), async (GbInstall r, GbFile f, CancellationToken c) =>
				{
					bool result2;
					if (r.Kind == "replace")
					{
						bool flag2 = f.IsArchive;
						if (flag2)
						{
							flag2 = ReplaceMods.HasAssets(await client.ArchiveContents(f.Id, c));
						}
						result2 = flag2;
					}
					else
					{
						result2 = (await client.Rb2ModsIn(f, c)).Count > 0;
					}
					return result2;
				}).GetAwaiter().GetResult();
				foreach (ModUpdate item6 in result)
				{
					Console.WriteLine($"{item6.Installed.File} ({item6.Installed.Kind}, file {item6.Installed.FileId}) -> {item6.File.Name} ({item6.File.Id}, {item6.File.Added:yyyy-MM-dd})");
				}
				if (result.Count == 0)
				{
					Console.WriteLine("No updates.");
				}
				return 0;
			}
			case "replace-repair":
				Console.WriteLine($"PS3 mod.toml written to {ReplaceMods.RepairPs3Manifests(game)} folder(s)");
				return 0;
			case "replace-list":
				foreach (ReplaceMod item7 in ReplaceMods.Installed(game))
				{
					Console.WriteLine($"{(item7.Enabled ? "on " : "off")} {item7.Name}: {item7.Keys.Count} keys ({ReplaceMods.Describe(item7.Keys)})");
				}
				foreach (var (path, source) in ReplaceMods.Clashes(ReplaceMods.Installed(game)))
				{
					Console.WriteLine("CLASH " + Path.GetFileName(path) + " vs " + string.Join(", ", source.Select(((ReplaceMod Other, List<string> Keys) l) => l.Other.Name + " [" + string.Join(",", l.Keys) + "]")));
				}
				return 0;
			case "organize":
			{
				List<IdMove> list = IdOrganizer.Plan(library, Enumerable.Contains(args, "pack"));
				foreach (IdMove item8 in list)
				{
					Console.WriteLine($"{item8.Package.Name} ({Path.GetFileName(item8.Mod.Path)}): {CharacterIds.Span(item8.Package)} -> {item8.To}  ({item8.Why})");
				}
				if (list.Count == 0)
				{
					Console.WriteLine("Nothing to move.");
				}
				if (Enumerable.Contains(args, "apply"))
				{
					foreach (string item9 in ModActions.Organize(game, list))
					{
						Console.WriteLine(item9);
					}
				}
				return 0;
			}
			case "change-id":
				if (args.Length >= 5)
				{
					Console.WriteLine(ModActions.ChangeId(game, Installed(args[2]).Path, args[3], int.Parse(args[4])));
					return 0;
				}
				break;
			case "enable":
				if (args.Length >= 4)
				{
					Console.WriteLine(ModActions.SetEnabled(game, Installed(args[2]), args[3] == "on"));
					return 0;
				}
				break;
			case "remove":
				if (args.Length >= 3)
				{
					Console.WriteLine(ModActions.Remove(game, Installed(args[2])));
					return 0;
				}
				break;
			case "chips":
			{
				ModLibrary library2 = ModLibrary.Scan(game);
				if (args.Length >= 3 && args[2] == "tidy")
				{
					foreach (string item10 in ChipRenders.Tidy(library2))
					{
						Console.WriteLine("moved " + item10);
					}
				}
				else
				{
					foreach (ChipRenders.Stale item11 in ChipRenders.Find(library2))
					{
						Console.WriteLine(Path.GetFileName(item11.File) + ": " + item11.Reason);
					}
				}
				return 0;
			}
			case "delete":
				if (args.Length >= 3)
				{
					ModActions.Delete(game, Installed(args[2]));
					Console.WriteLine("deleted (Recycle Bin)");
					return 0;
				}
				break;
			}
			return Usage();
			InstalledMod Installed(string text3)
			{
				return library.Mods.FirstOrDefault((InstalledMod m) => string.Equals(Path.GetFullPath(m.Path), Path.GetFullPath(text3), StringComparison.OrdinalIgnoreCase)) ?? throw new InvalidOperationException("Not installed: " + text3);
			}
		}
		catch (Exception ex) when ((ex is InvalidOperationException || ex is InvalidDataException || ex is IOException || ex is UnauthorizedAccessException || ex is FormatException) ? true : false)
		{
			Console.Error.WriteLine("Error: " + ex.Message);
			return 1;
		}
	}

	private static async Task<int> GameBanana(string[] args)
	{
		GameBananaClient client = new GameBananaClient();
		try
		{
			switch (args[0])
			{
			case "gb-list":
			{
				GbPage page = await client.Browse(1, GameBananaClient.Sorts[0].Key, null, (args.Length > 1) ? args[1] : null);
				Console.WriteLine($"{page.Total} mods");
				Dictionary<int, List<GbFile>> files = await client.Files(page.Mods.Select((GbMod m) => m.Id));
				foreach (GbMod mod in page.Mods)
				{
					List<string> rb2 = new List<string>();
					foreach (GbFile item in files.GetValueOrDefault(mod.Id) ?? new List<GbFile>())
					{
						List<string> list = rb2;
						list.AddRange(await client.Rb2ModsIn(item));
					}
					Console.WriteLine($"{mod.Id} {mod.Name} by {mod.Submitter} [{mod.Category}] images={mod.Images.Count} files={files.GetValueOrDefault(mod.Id)?.Count} rb2mod={string.Join(",", rb2)}");
				}
				return 0;
			}
			case "gb-link":
				if (args.Length > 1)
				{
					(int, int)? tuple = OneClick.Parse(args[1]);
					string value;
					if (tuple.HasValue)
					{
						(int, int) valueOrDefault = tuple.GetValueOrDefault();
						value = $"mod {valueOrDefault.Item1} file {valueOrDefault.Item2}";
					}
					else
					{
						value = "not a mod link";
					}
					Console.WriteLine(value);
					return 0;
				}
				break;
			case "gb-mod":
			{
				if (args.Length <= 1)
				{
					break;
				}
				GbProfile gbProfile = await client.Profile(int.Parse(args[1]));
				Console.WriteLine($"{gbProfile.Mod.Name} v{gbProfile.Mod.Version} downloads={gbProfile.Downloads}\n{gbProfile.Text.Substring(0, Math.Min(400, gbProfile.Text.Length))}");
				foreach (GbFile file2 in gbProfile.Files)
				{
					Console.WriteLine($"  {file2.Id} {file2.Name} {file2.Size} md5={file2.Md5} clean={file2.Clean}");
				}
				return 0;
			}
			case "gb-extract":
				if (args.Length <= 2)
				{
					break;
				}
				foreach (string item2 in ModDownloads.ExtractRb2Mods(args[1], args[2]))
				{
					Console.WriteLine("  " + item2 + " " + Rb2ModFile.Read(item2).Name);
				}
				return 0;
			case "gb-get":
			{
				if (args.Length <= 3)
				{
					break;
				}
				GbFile file = (await client.Profile(int.Parse(args[1]))).Files.First((GbFile f) => f.Id == int.Parse(args[2]));
				string text = await client.Download(file, args[3], new Progress<double>((double _) =>
				{
				}));
				Console.WriteLine($"downloaded {text} ({new FileInfo(text).Length} bytes, MD5 ok)");
				try
				{
					foreach (string item3 in ModDownloads.ExtractRb2Mods(text, Path.Combine(args[3], "rb2mod")))
					{
						Console.WriteLine("  " + item3);
					}
				}
				catch (InvalidDataException ex)
				{
					Console.WriteLine("  " + ex.Message);
				}
				return 0;
			}
			}
		}
		catch (Exception ex2) when ((ex2 is HttpRequestException || ex2 is InvalidDataException || ex2 is TaskCanceledException || ex2 is IOException) ? true : false)
		{
			Console.Error.WriteLine("Error: " + ex2.Message);
			return 1;
		}
		return Usage();
	}

	private static int Usage()
	{
		Console.Error.WriteLine("--cli map|list GAME | plan|install GAME FILE | change-id GAME MODFILE FOLDER ID | enable GAME MODFILE on|off | remove GAME MODFILE");
		return 2;
	}
}
