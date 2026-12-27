using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Text;

namespace RB2ModCore;

/// <summary>The game program that Game/build.sh makes. It reads the disc image or folder directly and takes its settings from rb2.toml.</summary>
public static class NativeGame
{
	/// <summary>The program in this folder, or null.</summary>
	public static string? Program(string root)
	{
		string path = Path.Combine(root, OperatingSystem.IsWindows() ? "rb2.exe" : "rb2");
		return File.Exists(path) ? path : null;
	}

	/// <summary>The player's disc image or game folder, or null when none is chosen or it is gone.</summary>
	public static string? Source(string root)
	{
		string file = ConfigFile(root);
		string? path = File.Exists(file) ? Get(File.ReadAllText(file), "title.game_root") : null;
		return File.Exists(path) || Directory.Exists(path) ? path : null;
	}

	/// <summary>The library with the game's translated code, built on the player's computer.</summary>
	public static string Code(string root) => Path.Combine(root, OperatingSystem.IsWindows() ? "rb2_game.dll" : "librb2_game.so");

	internal static string CodeVersion(string root) => Path.Combine(root, "rb2_game.version");

	internal static string CompilerVersion(string root) => Path.Combine(root, "compiler", "version");

	/// <summary>Whether that library is there and fits this version of the port. Without the folder compiler, as after Game/build.sh, it only has to be there.</summary>
	public static bool HasCode(string root) => File.Exists(Code(root)) && (!File.Exists(CompilerVersion(root))
		|| (File.Exists(CodeVersion(root)) && File.ReadAllText(CodeVersion(root)) == File.ReadAllText(CompilerVersion(root))));

	/// <summary>One of the game's own pictures that the launcher took from the player's disc: background.jpg, icon.png or logo.bgra. Null before that.</summary>
	public static string? Picture(string root, string name)
	{
		string path = Path.Combine(root, "artwork", name);
		return File.Exists(path) ? path : null;
	}

	public static ProcessStartInfo Start(string root) => new(Program(root)!, ["--app.root=" + root]) { WorkingDirectory = root, UseShellExecute = false };

	/// <summary>Writes ~ for the player's home folder in the logs of games that have ended: logs go into bug reports, and that folder often has the player's name.</summary>
	public static void HideHome(string root, string home)
	{
		string logs = Path.Combine(root, "logs");
		if (home.Length < 2 || !Directory.Exists(logs)) return;
		string name = Encoding.Latin1.GetString(Encoding.UTF8.GetBytes(home));  // Latin-1 keeps every byte of the log as it is
		foreach (string log in Directory.GetFiles(logs, "*.log"))
		{
			try
			{
				string text = File.ReadAllText(log, Encoding.Latin1);
				string hidden = text.Replace(name + "/", "~/").Replace(name + "\\", "~\\");
				if (hidden != text) File.WriteAllText(log, hidden, Encoding.Latin1);
			}
			catch (Exception e) when (e is IOException or UnauthorizedAccessException)
			{
				// in use or read-only: the next time
			}
		}
	}

	/// <summary>Writes these settings to rb2.toml. What else is in there stays: the game's own settings screen saves there too.</summary>
	public static void Save(string root, IEnumerable<KeyValuePair<string, object>> settings)
	{
		string file = ConfigFile(root), text = File.Exists(file) ? File.ReadAllText(file) : "";
		foreach ((string name, object value) in settings) text = Set(text, name, value);
		File.WriteAllText(file + ".tmp", text);
		File.Move(file + ".tmp", file, overwrite: true);
	}

	/// <summary>A setting as it is in rb2.toml, or null.</summary>
	public static string? Load(string root, string name) => File.Exists(ConfigFile(root)) ? Get(File.ReadAllText(ConfigFile(root)), name) : null;

	/// <summary>The game's save files, one for each player profile.</summary>
	public static string[] Saves(string root)
	{
		string user = Path.Combine(root, "user");
		if (!Directory.Exists(user)) return [];
		string backups = Path.Combine(user, "backups") + Path.DirectorySeparatorChar;
		return Array.FindAll(Directory.GetFiles(user, "DB_SAVE", SearchOption.AllDirectories), file => !file.StartsWith(backups));
	}

	/// <summary>Lets the game unlock everything in the save file, the next time it runs. Gives the folder with a copy of the save files, or null if there were none.</summary>
	public static string? UnlockAll(string root, bool on)
	{
		string? backup = null;
		if (on)
			foreach (string save in Saves(root))
			{
				backup ??= Path.Combine(root, "user", "backups", FormattableString.Invariant($"{DateTime.Now:yyyy-MM-dd_HHmmss}"));
				string copy = Path.Combine(backup, Path.GetRelativePath(Path.Combine(root, "user"), save));
				Directory.CreateDirectory(Path.GetDirectoryName(copy)!);
				File.Copy(save, copy);
			}
		Save(root, [new("rb2.unlock_all", on)]);
		return backup;
	}

	private static string ConfigFile(string root) => Path.Combine(root, "rb2.toml");

	private static string Quote(string text) => "\"" + text.Replace("\\", "\\\\").Replace("\"", "\\\"") + "\"";

	/// <summary>`name` is table.key, as in gpu.vsync. Knows only the form that the game writes: one line for each key, under its [table].</summary>
	internal static string Set(string text, string name, object value)
	{
		string written = value switch { bool b => b ? "true" : "false", string s => Quote(s), _ => FormattableString.Invariant($"{value}") };
		List<string> lines = [.. text.ReplaceLineEndings("\n").TrimEnd('\n').Split('\n')];
		(int end, int line) = Find(lines, name);
		string entry = $"{name[(name.LastIndexOf('.') + 1)..]} = {written}";
		if (line >= 0) lines[line] = entry;
		else if (end > 0) lines.Insert(end, entry);
		else lines.AddRange([$"[{name[..name.LastIndexOf('.')]}]", entry]);
		return string.Join('\n', lines).TrimStart('\n') + "\n";
	}

	internal static string? Get(string text, string name)
	{
		string[] lines = text.ReplaceLineEndings("\n").Split('\n');
		int line = Find(lines, name).Line;
		if (line < 0) return null;
		string value = lines[line][(lines[line].IndexOf('=') + 1)..].Trim();
		if (value.Length >= 2 && value[0] == '\'' && value[^1] == '\'') return value[1..^1];
		if (value.Length >= 2 && value[0] == '"' && value[^1] == '"') value = value[1..^1];
		return System.Text.RegularExpressions.Regex.Replace(value, @"\\(.)", "$1");
	}

	/// <summary>The line after the last one of the table, 0 if there is no such table, and the line of the key, -1 if there is none.</summary>
	private static (int End, int Line) Find(IReadOnlyList<string> lines, string name)
	{
		int dot = name.LastIndexOf('.'), end = 0;
		for (int i = 0; i < lines.Count; i++)
		{
			string line = lines[i].Trim();
			if (end > 0 && line.StartsWith('[')) break;
			if (line == $"[{name[..dot]}]" || (end > 0 && line.Length > 0)) end = i + 1;
			if (end > 0 && line.Split('=')[0].Trim() == name[(dot + 1)..]) return (end, i);
		}
		return (end, -1);
	}
}
