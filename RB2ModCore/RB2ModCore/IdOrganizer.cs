using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;

namespace RB2ModCore;

public static class IdOrganizer
{
	public static List<IdMove> Plan(ModLibrary library, bool pack)
	{
		Dictionary<int, string> placed = new Dictionary<int, string>();
		for (int i = 0; i <= 100; i++)
		{
			placed[i] = "Raging Blast 2's own characters";
		}
		List<(InstalledMod, PackageInfo)> list = new List<(InstalledMod, PackageInfo)>();
		foreach (var (installedMod, packageInfo) in CharacterIds.Characters(library))
		{
			if (installedMod.Source == ModSource.Package && !packageInfo.RetailEdit)
			{
				list.Add((installedMod, packageInfo));
				continue;
			}
			string value = installedMod.Source switch
			{
				ModSource.Game => packageInfo.Name + " (the game's Raging Blast 1 roster)", 
				ModSource.WorkingFolder => packageInfo.Name + " (Engine folder)", 
				_ => packageInfo.Name, 
			};
			foreach (FormInfo form in packageInfo.Forms)
			{
				placed.TryAdd(form.Id, value);
			}
		}
		GameInstall game = library.Game;
		list = list.OrderBy(((InstalledMod Mod, PackageInfo Package) c) => LoadOrder(c.Mod)).ThenBy(((InstalledMod Mod, PackageInfo Package) c) => Path.GetFileName(c.Mod.Path), StringComparer.OrdinalIgnoreCase).ToList();
		Func<HashSet<int>> func = () => placed.Keys.ToHashSet();
		List<IdMove> list2 = new List<IdMove>();
		if (pack)
		{
			foreach (var item8 in list.OrderBy(((InstalledMod Mod, PackageInfo Package) c) => c.Package.Forms.Min((FormInfo f) => f.Id)))
			{
				InstalledMod item = item8.Item1;
				PackageInfo item2 = item8.Item2;
				int num = CharacterIds.FreeStart(func(), item2);
				if (num != item2.Id)
				{
					list2.Add(new IdMove(item, item2, num, Clash(item2, placed) ?? ((num < item2.Id) ? "closes the gap below it" : "its IDs are taken")));
				}
				Place(item, item2, num);
			}
			return list2;
		}
		List<(InstalledMod, PackageInfo, string)> list3 = new List<(InstalledMod, PackageInfo, string)>();
		List<(InstalledMod, PackageInfo)> list4 = new List<(InstalledMod, PackageInfo)>();
		foreach (var item9 in list)
		{
			InstalledMod item3 = item9.Item1;
			PackageInfo item4 = item9.Item2;
			string text = Clash(item4, placed);
			if (text != null)
			{
				list3.Add((item3, item4, text));
				continue;
			}
			Place(item3, item4, item4.Id);
			if (item4.Forms.Max((FormInfo f) => f.Id) > 255)
			{
				list4.Add((item3, item4));
			}
		}
		foreach (var item10 in list3)
		{
			InstalledMod item5 = item10.Item1;
			PackageInfo item6 = item10.Item2;
			string item7 = item10.Item3;
			int num2 = CharacterIds.FreeStart(func(), item6);
			list2.Add(new IdMove(item5, item6, num2, item7));
			Place(item5, item6, num2);
		}
		foreach (var (mod, packageInfo2) in list4)
		{
			foreach (FormInfo form2 in packageInfo2.Forms)
			{
				placed.Remove(form2.Id);
			}
			int num3 = CharacterIds.FreeStart(func(), packageInfo2);
			if (CharacterIds.Shifted(packageInfo2, num3).Max() <= 255)
			{
				list2.Add(new IdMove(mod, packageInfo2, num3, "past 255: no other character could transform into it"));
				Place(mod, packageInfo2, num3);
			}
			else
			{
				Place(mod, packageInfo2, packageInfo2.Id);
			}
		}
		return list2;
		int LoadOrder(InstalledMod installedMod2)
		{
			return (!string.Equals(Path.GetDirectoryName(installedMod2.Path), game.Modloader, StringComparison.OrdinalIgnoreCase)) ? 1 : 0;
		}
		void Place(InstalledMod installedMod2, PackageInfo package, int start)
		{
			foreach (int item11 in CharacterIds.Shifted(package, start))
			{
				placed[item11] = package.Name + " (" + Path.GetFileName(installedMod2.Path) + ")";
			}
		}
	}

	private static string? Clash(PackageInfo package, Dictionary<int, string> placed)
	{
		foreach (FormInfo item in package.Forms.OrderBy((FormInfo f) => f.Id))
		{
			if (item.Id <= 100)
			{
				return $"ID {item.Id} is one of Raging Blast 2's own (0..100)";
			}
			if (placed.TryGetValue(item.Id, out string value))
			{
				return $"ID {item.Id} is also used by {value}";
			}
		}
		return null;
	}
}
