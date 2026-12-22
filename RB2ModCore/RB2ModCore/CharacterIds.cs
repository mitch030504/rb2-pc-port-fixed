using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Runtime.CompilerServices;

namespace RB2ModCore;

public static class CharacterIds
{
	public const int FirstAddOn = 101;

	public const int LastByte = 255;

	public const int Reserved = 100;

	public const int GameCharacters = 100;

	public static HashSet<int> Used(ModLibrary library, InstalledMod? except = null, string? exceptFolder = null)
	{
		IReadOnlyCollection<InstalledMod> except2;
		if (except != null)
		{
			IReadOnlyCollection<InstalledMod> readOnlyCollection = new _003C_003Ez__ReadOnlySingleElementList<InstalledMod>(except);
			except2 = readOnlyCollection;
		}
		else
		{
			IReadOnlyCollection<InstalledMod> readOnlyCollection = Array.Empty<InstalledMod>();
			except2 = readOnlyCollection;
		}
		return Used(library, except2, exceptFolder);
	}

	public static HashSet<int> Used(ModLibrary library, IReadOnlyCollection<InstalledMod> except, string? exceptFolder = null)
	{
		HashSet<int> hashSet = Enumerable.Range(0, 101).ToHashSet();
		foreach (var (value, packageInfo) in Characters(library))
		{
			if (except.Contains(value) && (exceptFolder == null || packageInfo.Folder == exceptFolder))
			{
				continue;
			}
			foreach (FormInfo form in packageInfo.Forms)
			{
				hashSet.Add(form.Id);
			}
		}
		return hashSet;
	}

	public static int FreeRun(HashSet<int> used, int forms)
	{
		forms = Math.Max(1, forms);
		for (int i = 101; i + forms - 1 <= 255; i++)
		{
			if (Free(i))
			{
				return i;
			}
		}
		int j;
		for (j = 256; !Free(j); j++)
		{
		}
		return j;
		bool Free(int start)
		{
			if (start != 100)
			{
				return !Enumerable.Range(start, forms).Any(used.Contains);
			}
			return false;
		}
	}

	public static List<int> Shifted(PackageInfo package, int start)
	{
		return package.Forms.Select((FormInfo f) => f.Id - package.Id + start).ToList();
	}

	public static int FreeStart(HashSet<int> used, PackageInfo package)
	{
		int num = Shifted(package, 0).Max();
		for (int i = 101; i + num <= 255; i++)
		{
			if (Free(i))
			{
				return i;
			}
		}
		int j;
		for (j = 256; !Free(j); j++)
		{
		}
		return j;
		bool Free(int start)
		{
			return Shifted(package, start).All((int id) => id >= 101 && !used.Contains(id));
		}
	}

	public static bool Fits(HashSet<int> used, int start, int forms)
	{
		if (start >= 101 && start != 100)
		{
			return !Enumerable.Range(start, Math.Max(1, forms)).Any(used.Contains);
		}
		return false;
	}

	public static IEnumerable<(InstalledMod Owner, PackageInfo Package)> Characters(ModLibrary library)
	{
		return library.GameRoster.Concat(library.Mods.Where((InstalledMod m) => m.Enabled)).SelectMany((InstalledMod m) => from p in m.Packages
			where p.Kind == "character"
			select (m: m, p: p));
	}

	public static List<CharacterSlot> Map(ModLibrary library)
	{
		List<(InstalledMod, PackageInfo)> list = Characters(library).ToList();
		Dictionary<int, List<(InstalledMod, PackageInfo)>> dictionary = new Dictionary<int, List<(InstalledMod, PackageInfo)>>();
		foreach (var item3 in list)
		{
			foreach (FormInfo form in item3.Item2.Forms)
			{
				List<(InstalledMod, PackageInfo)> list4;
				if (!dictionary.TryGetValue(form.Id, out var value))
				{
					List<(InstalledMod, PackageInfo)> list2 = (dictionary[form.Id] = new List<(InstalledMod, PackageInfo)>());
					list4 = list2;
				}
				else
				{
					list4 = value;
				}
				list4.Add(item3);
			}
		}
		HashSet<int> hashSet = dictionary.Keys.ToHashSet();
		List<CharacterSlot> list5 = new List<CharacterSlot>();
		foreach (var item4 in list)
		{
			(InstalledMod, PackageInfo) key = item4;
			InstalledMod owner = key.Item1;
			PackageInfo package = key.Item2;
			List<IdIssue> list6 = new List<IdIssue>();
			bool flag = owner.Source != ModSource.Game;
			Dictionary<(InstalledMod, PackageInfo), List<int>> dictionary2 = new Dictionary<(InstalledMod, PackageInfo), List<int>>();
			List<int> value3;
			foreach (FormInfo form2 in package.Forms)
			{
				foreach (var item5 in dictionary[form2.Id].Where(((InstalledMod Owner, PackageInfo Package) o) => o.Owner != owner || o.Package != package))
				{
					List<int> list8;
					if (!dictionary2.TryGetValue(item5, out var value2))
					{
						value3 = (dictionary2[item5] = new List<int>());
						list8 = value3;
					}
					else
					{
						list8 = value2;
					}
					list8.Add(form2.Id);
				}
			}
			foreach (KeyValuePair<(InstalledMod, PackageInfo), List<int>> item6 in dictionary2)
			{
				item6.Deconstruct(out key, out value3);
				(InstalledMod, PackageInfo) tuple = key;
				InstalledMod item = tuple.Item1;
				PackageInfo item2 = tuple.Item2;
				string text = Range(value3);
				if (item2.Folder == package.Folder && (owner.Source == ModSource.WorkingFolder || item.Source == ModSource.WorkingFolder))
				{
					list6.Add(new IdIssue(IssueLevel.Note, (owner.Source == ModSource.WorkingFolder) ? ("Also installed as " + item.Name + ": the game uses this working folder.") : ("The Engine's working folder of " + package.Folder + " is used instead of this one.")));
				}
				else
				{
					list6.Add(new IdIssue(IssueLevel.Error, text + " also used by " + ((item.Source == ModSource.Game) ? (item2.Name + " (the game's Raging Blast 1 roster)") : (item2.Name + " (" + ((item.Source == ModSource.Package) ? Path.GetFileName(item.Path) : item.Name) + ")")) + ": only one of them shows in the game."));
				}
			}
			foreach (FormInfo form3 in package.Forms)
			{
				string text2 = ((package.Forms.Count > 1) ? $"Form {form3.Id}{((form3.Name.Length > 0) ? (" (" + form3.Name + ")") : "")}" : $"ID {form3.Id}");
				if (flag && !package.RetailEdit && form3.Id <= 100)
				{
					list6.Add(new IdIssue(IssueLevel.Error, text2 + " is one of Raging Blast 2's own characters (0..100): move it to 101 or more."));
				}
				if (form3.PresentationId > 255)
				{
					list6.Add(new IdIssue(IssueLevel.Error, $"{text2}: its picture number {form3.PresentationId} is past 255; the game reads one byte."));
				}
				foreach (int destination in form3.Destinations)
				{
					if (destination > 255)
					{
						list6.Add(new IdIssue(IssueLevel.Error, $"{text2} transforms into {destination}, past 255: the game reads one byte, the transformation breaks."));
					}
					else if (destination > 100 && !hashSet.Contains(destination))
					{
						list6.Add(new IdIssue(IssueLevel.Warning, $"{text2} transforms into {destination}, which nothing installed has."));
					}
				}
			}
			if (flag && package.Forms.Any((FormInfo f) => f.Id > 255) && list6.All((IdIssue i) => !i.Text.Contains("past 255")))
			{
				list6.Add(new IdIssue(IssueLevel.Note, "IDs past 255: fine on their own, but no other character can transform into it."));
			}
			list5.Add(new CharacterSlot(owner, package, list6));
		}
		return (from s in list5
			orderby s.Id, (!s.FromGame) ? 1 : 0
			select s).ToList();
	}

	public static string Range(IReadOnlyCollection<int> ids)
	{
		List<int> list = ids.Distinct().Order().ToList();
		if (list.Count == 1)
		{
			return $"ID {list[0]} is";
		}
		if (list[list.Count - 1] - list[0] != list.Count - 1)
		{
			return "IDs " + string.Join(", ", list) + " are";
		}
		DefaultInterpolatedStringHandler defaultInterpolatedStringHandler = new DefaultInterpolatedStringHandler(9, 2);
		defaultInterpolatedStringHandler.AppendLiteral("IDs ");
		defaultInterpolatedStringHandler.AppendFormatted(list[0]);
		defaultInterpolatedStringHandler.AppendLiteral("–");
		defaultInterpolatedStringHandler.AppendFormatted(list[list.Count - 1]);
		defaultInterpolatedStringHandler.AppendLiteral(" are");
		return defaultInterpolatedStringHandler.ToStringAndClear();
	}

	public static string Span(PackageInfo package)
	{
		List<int> list = package.Forms.Select((FormInfo f) => f.Id).Distinct().Order()
			.ToList();
		List<string> list2 = new List<string>();
		for (int num = 0; num < list.Count; num++)
		{
			int num2 = list[num];
			for (; num + 1 < list.Count && list[num + 1] == list[num] + 1; num++)
			{
			}
			list2.Add((list[num] == num2) ? $"{num2}" : $"{num2}–{list[num]}");
		}
		return string.Join(", ", list2);
	}

	public static List<(int Start, int Count)> FreeRuns(HashSet<int> used)
	{
		List<(int, int)> list = new List<(int, int)>();
		for (int i = 101; i <= 255; i++)
		{
			if (!used.Contains(i))
			{
				int num = i;
				for (; i + 1 <= 255 && !used.Contains(i + 1); i++)
				{
				}
				list.Add((num, i - num + 1));
			}
		}
		return list;
	}
}
