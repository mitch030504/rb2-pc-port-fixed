using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Runtime.InteropServices;
using Avalonia;
using RB2ModCore;

namespace RB2ModManager;

public static class Program
{
	public static string? GameFolder { get; private set; }

	public static List<string> OpenFiles { get; } = new List<string>();

	public static string? PreviewPath { get; private set; }

	public static string PreviewPage { get; private set; } = "installed";

	public static string? OneClickLink { get; private set; }

	public static bool IsWine { get; } = DetectWine();

	[STAThread]
	public static int Main(string[] args)
	{
		if (args.Length >= 1 && args[0] == "--cli")
		{
			return Cli.Run(args[1..]);
		}
		for (int i = 0; i < args.Length; i++)
		{
			string text = args[i];
			if (text.Equals("--game", StringComparison.OrdinalIgnoreCase) && i + 1 < args.Length)
			{
				GameFolder = args[++i];
			}
			else if (text.Equals("--render-preview", StringComparison.OrdinalIgnoreCase) && i + 1 < args.Length)
			{
				PreviewPath = Path.GetFullPath(args[++i]);
			}
			else if (text.Equals("--page", StringComparison.OrdinalIgnoreCase) && i + 1 < args.Length)
			{
				PreviewPage = args[++i].ToLowerInvariant();
			}
			else if (OneClick.IsLink(text))
			{
				OneClickLink = text;
			}
			else if ((text.EndsWith(".rb2mod", StringComparison.OrdinalIgnoreCase) || Enumerable.Contains(GameBananaClient.Archives, Path.GetExtension(text).ToLowerInvariant())) && File.Exists(text))
			{
				OpenFiles.Add(Path.GetFullPath(text));
			}
		}
		if (OneClickLink != null && PreviewPath == null && OneClick.SendToRunning(OneClickLink))
		{
			return 0;
		}
		try
		{
			return BuildAvaloniaApp().StartWithClassicDesktopLifetime(args);
		}
		catch (Exception exception)
		{
			WriteCrashLog(exception);
			return 1;
		}
	}

	public static AppBuilder BuildAvaloniaApp()
	{
		Win32PlatformOptions win32PlatformOptions = new Win32PlatformOptions
		{
			OverlayPopups = true
		};
		if (IsWine)
		{
			win32PlatformOptions.RenderingMode = new _003C_003Ez__ReadOnlySingleElementList<Win32RenderingMode>(Win32RenderingMode.Software);
			win32PlatformOptions.CompositionMode = new _003C_003Ez__ReadOnlySingleElementList<Win32CompositionMode>(Win32CompositionMode.RedirectionSurface);
		}
		return AppBuilder.Configure<App>().UsePlatformDetect().UseWaylandWithFallback().WithInterFont()
			.With(win32PlatformOptions);
	}

	private static bool DetectWine()
	{
		try
		{
			nint handle;
			nint address;
			return NativeLibrary.TryLoad("ntdll.dll", out handle) && NativeLibrary.TryGetExport(handle, "wine_get_version", out address);
		}
		catch
		{
			return false;
		}
	}

	public static void WriteCrashLog(Exception exception)
	{
		try
		{
			string text = Path.Combine(AppContext.BaseDirectory, "Logs");
			Directory.CreateDirectory(text);
			string text2 = exception.ToString();
			string folderPath = Environment.GetFolderPath(Environment.SpecialFolder.UserProfile);
			if (folderPath.Length > 3)
			{
				text2 = text2.Replace(folderPath, "<profile>", StringComparison.OrdinalIgnoreCase);
			}
			File.WriteAllText(Path.Combine(text, "modmanager-crash.log"), $"Raging Blast 2 Mod Manager {typeof(Program).Assembly.GetName().Version}\n\n{text2}");
		}
		catch
		{
		}
	}
}
