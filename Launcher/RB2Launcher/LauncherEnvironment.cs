using System;
using System.IO;
using System.Runtime.Intrinsics.X86;
using Microsoft.Win32;

namespace RB2Launcher;

public static class LauncherEnvironment
{
	public const string GameExecutableName = "Raging Blast 2.exe";

	public static string InstallRoot { get; } = ResolveInstallRoot();

	/// <summary>The new game program, made by Game/build.sh, is here. Else the launcher works with the original port's program.</summary>
	public static bool IsNative => RB2ModCore.NativeGame.Program(InstallRoot) != null;

	public static bool IsWine { get; } = DetectWine();

	public static bool IsSteamDeck { get; } = Environment.GetEnvironmentVariable("SteamDeck") == "1";

	public static bool CpuSupported { get; } = Sse42.IsSupported && Popcnt.IsSupported;

	public static string PlatformLabel
	{
		get
		{
			if (!IsSteamDeck)
			{
				if (!IsWine)
				{
					return OperatingSystem.IsLinux() ? "Linux" : "Windows";
				}
				return "Linux · Proton/Wine";
			}
			return "Steam Deck";
		}
	}

	private static string ResolveInstallRoot()
	{
		string fullPath = Path.GetFullPath(AppContext.BaseDirectory);
		if (File.Exists(Path.Combine(fullPath, "Raging Blast 2.exe")) || RB2ModCore.NativeGame.Program(fullPath) != null)
		{
			return fullPath;
		}
		string text = Directory.GetParent(fullPath.TrimEnd(Path.DirectorySeparatorChar))?.FullName;
		if (text != null && (File.Exists(Path.Combine(text, "Raging Blast 2.exe")) || RB2ModCore.NativeGame.Program(text) != null))
		{
			return text;
		}
		return fullPath;
	}

	public static bool IsInstallWritable(string? root = null)
	{
		string text = Path.Combine(root ?? InstallRoot, "Config");
		try
		{
			Directory.CreateDirectory(text);
			string path = Path.Combine(text, ".write-probe-" + Environment.ProcessId);
			File.WriteAllText(path, "ok");
			File.Delete(path);
			return true;
		}
		catch
		{
			return false;
		}
	}

	private static bool DetectWine()
	{
		if (!OperatingSystem.IsWindows())
		{
			return false;
		}
		if (Environment.GetEnvironmentVariable("RB2_LAUNCHER_AS_WINE") == "1")
		{
			return true;
		}
		try
		{
			using RegistryKey registryKey = Registry.CurrentUser.OpenSubKey("Software\\Wine");
			if (registryKey != null)
			{
				return true;
			}
			using RegistryKey registryKey2 = Registry.LocalMachine.OpenSubKey("Software\\Wine");
			return registryKey2 != null;
		}
		catch
		{
			return false;
		}
	}
}
