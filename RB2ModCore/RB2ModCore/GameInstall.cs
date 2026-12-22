using System;
using System.ComponentModel;
using System.Diagnostics;
using System.IO;

namespace RB2ModCore;

public sealed class GameInstall
{
	public const string GameExe = "Raging Blast 2.exe";

	public string Root { get; }

	public string Modloader => Path.Combine(Root, "Modloader");

	public string Mods => Path.Combine(Modloader, "Mods");

	public string Disabled => Path.Combine(Mods, "Disabled");

	public string Removed => Path.Combine(Mods, "Removed");

	public string WorkingFolders => Path.Combine(Modloader, "Characters");

	public string Rb1Roster => Path.Combine(Root, "content", "rb1", "characters");

	public bool Valid
	{
		get
		{
			if (!File.Exists(Path.Combine(Root, "Raging Blast 2.exe")) && NativeGame.Program(Root) == null)
			{
				return Directory.Exists(Modloader);
			}
			return true;
		}
	}

	public GameInstall(string root)
	{
		Root = Path.GetFullPath(root);
	}

	public static GameInstall? Find(string start)
	{
		for (DirectoryInfo directoryInfo = new DirectoryInfo(Path.GetFullPath(start)); directoryInfo != null; directoryInfo = directoryInfo.Parent)
		{
			if (File.Exists(Path.Combine(directoryInfo.FullName, "Raging Blast 2.exe")) || NativeGame.Program(directoryInfo.FullName) != null || Directory.Exists(Path.Combine(directoryInfo.FullName, "Modloader", "Mods")))
			{
				return new GameInstall(directoryInfo.FullName);
			}
		}
		return null;
	}

	public bool GameRunning()
	{
		if (HostShell.RunsUnderWine(GameExe))
		{
			return true;
		}
		Process[] processesByName = [.. Process.GetProcessesByName(Path.GetFileNameWithoutExtension("Raging Blast 2.exe")), .. Process.GetProcessesByName("rb2")];
		foreach (Process process in processesByName)
		{
			try
			{
				using (process)
				{
					string text = process.MainModule?.FileName;
					if (text != null && Path.GetFullPath(text).StartsWith(Root, StringComparison.OrdinalIgnoreCase))
					{
						return true;
					}
				}
			}
			catch (Exception ex) when ((ex is Win32Exception || ex is InvalidOperationException || ex is NotSupportedException) ? true : false)
			{
				return true;
			}
		}
		return false;
	}
}
