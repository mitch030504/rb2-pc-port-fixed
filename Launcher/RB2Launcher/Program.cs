using System;
using System.IO;
using System.Linq;
using Avalonia;

namespace RB2Launcher;

public static class Program
{
	public static string? PreviewPath { get; private set; }

	public static bool PreviewAbout { get; private set; }

	public static bool PreviewUpdate { get; private set; }

	public static bool PreviewInstall { get; private set; }

	public static bool PreviewNewSave { get; private set; }

	public static bool PreviewUnlock { get; private set; }

	public static bool PreviewInput { get; private set; }

	public static bool PreviewExtras { get; private set; }

	public static bool PreviewController { get; private set; }

	public static bool PreviewPlayStation { get; private set; }

	public static bool JustUpdated { get; private set; }

	[STAThread]
	public static int Main(string[] args)
	{
		if (args.Length == 3 && args[0] == "--updater-keygen")
		{
			return UpdateService.MakeKeys(args[1], args[2]);
		}
		JustUpdated = args.Contains("--just-updated", StringComparer.OrdinalIgnoreCase);
		if (args.Length >= 2 && args[0] == "--updater-test")
		{
			return UpdateService.Test(args[1], args[2..]);
		}
		if (args.Length == 4 && args[0] == "--install-test")
		{
			return GameInstaller.Test(args[1], args[2], args[3]);
		}
		if (args.Length == 2 && args[0] == "--content-test")
		{
			return ContentService.Test(args[1]);
		}
		if (args.Length == 4 && args[0] == "--download-idle-test")
		{
			return ContentService.IdleTest(args[1], args[2], args[3]);
		}
		if (args.Length == 3 && args[0] == "--updater-sign")
		{
			return UpdateService.Sign(args[1], args[2]);
		}
		if (args.Length == 4 && args[0] == "--verify-test")
		{
			return UpdateService.VerifyTest(args[1], args[2], args[3]);
		}
		if (args.Length >= 1 && args[0].Equals("--prepare", StringComparison.OrdinalIgnoreCase))
		{
			return Prepare.Run(args[1..]);
		}
		if (args.Length == 2 && args[0] == "--unlock-test")
		{
			try
			{
				MainWindow.UnlockEverything(args[1]);
				return 0;
			}
			catch (Exception ex) when ((ex is IOException || ex is UnauthorizedAccessException) ? true : false)
			{
				return 1;
			}
		}
		if (args.Contains("--self-test", StringComparer.OrdinalIgnoreCase))
		{
			return SelfTest.Run();
		}
		int num = Array.FindIndex(args, (string a) => a.Equals("--render-preview", StringComparison.OrdinalIgnoreCase));
		if (num >= 0 && num + 1 < args.Length)
		{
			PreviewPath = Path.GetFullPath(args[num + 1]);
			PreviewAbout = args.Contains("--about", StringComparer.OrdinalIgnoreCase);
			PreviewUpdate = args.Contains("--update", StringComparer.OrdinalIgnoreCase);
			PreviewInstall = args.Contains("--install", StringComparer.OrdinalIgnoreCase);
			PreviewNewSave = args.Contains("--new-save", StringComparer.OrdinalIgnoreCase);
			PreviewUnlock = args.Contains("--unlock", StringComparer.OrdinalIgnoreCase);
			PreviewInput = args.Contains("--input", StringComparer.OrdinalIgnoreCase);
			PreviewExtras = args.Contains("--extras", StringComparer.OrdinalIgnoreCase);
			PreviewController = args.Contains("--controller", StringComparer.OrdinalIgnoreCase);
			PreviewPlayStation = args.Contains("--ps", StringComparer.OrdinalIgnoreCase);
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
		AppBuilder appBuilder = AppBuilder.Configure<App>().UsePlatformDetect().UseWaylandWithFallback().WithInterFont();
		Win32PlatformOptions win32PlatformOptions = new Win32PlatformOptions
		{
			OverlayPopups = true
		};
		if (LauncherEnvironment.IsWine)
		{
			win32PlatformOptions.RenderingMode = new _003C_003Ez__ReadOnlySingleElementList<Win32RenderingMode>(Win32RenderingMode.Software);
			win32PlatformOptions.CompositionMode = new _003C_003Ez__ReadOnlySingleElementList<Win32CompositionMode>(Win32CompositionMode.RedirectionSurface);
		}
		return appBuilder.With(win32PlatformOptions);
	}

	public static void WriteCrashLog(Exception exception)
	{
		try
		{
			string text = Path.Combine(LauncherEnvironment.InstallRoot, "Logs");
			Directory.CreateDirectory(text);
			File.WriteAllText(Path.Combine(text, "launcher-crash.log"), $"Raging Blast 2 Launcher {typeof(Program).Assembly.GetName().Version}\nPlatform: {LauncherEnvironment.PlatformLabel}\n\n" + Redact(exception.ToString()));
		}
		catch
		{
		}
	}

	private static string Redact(string text)
	{
		string text2 = LauncherEnvironment.InstallRoot.TrimEnd(new char[2] { '\\', '/' });
		if (text2.Length > 3)
		{
			text = text.Replace(text2, "<game>", StringComparison.OrdinalIgnoreCase);
		}
		string folderPath = Environment.GetFolderPath(Environment.SpecialFolder.UserProfile);
		if (folderPath.Length > 3)
		{
			text = text.Replace(folderPath, "<profile>", StringComparison.OrdinalIgnoreCase);
		}
		return text;
	}
}
