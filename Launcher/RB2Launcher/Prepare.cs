using System;
using System.IO;
using System.Net.Http;
using System.Text;
using System.Text.Json;
using System.Threading.Tasks;

namespace RB2Launcher;

public static class Prepare
{
	private sealed class SyncProgress<T>(Action<T> report) : IProgress<T>
	{
		public void Report(T value)
		{
			report(value);
		}
	}

	private static string MarkerPath(string root)
	{
		return Path.Combine(root, "assets", "prepared.json");
	}

	public static int Run(string[] args)
	{
		StreamWriter output = new StreamWriter(Console.OpenStandardOutput(), new UTF8Encoding(encoderShouldEmitUTF8Identifier: false))
		{
			AutoFlush = true
		};
		double lastShare = -1.0;
		string lastText = "";
		string text = GameArgument(args);
		string installRoot = LauncherEnvironment.InstallRoot;
		try
		{
			if (File.Exists(MarkerPath(installRoot)))
			{
				File.Delete(MarkerPath(installRoot));
			}
			if (GameInstaller.IsInstalled(installRoot))
			{
				Progress(LauncherEnvironment.IsNative ? 1.0 : 0.6, "The game's files are already installed");
			}
			else
			{
				if (text == null)
				{
					Say("The game's files are not installed yet. Pick your " + GameInstaller.RequiredGame + " disc image (.iso) or its folder on the setup screen, then press Set Up again.");
					return 3;
				}
				Progress(0.0, "Checking your copy of the game");
				string result = GameInstaller.InstallAsync(text, installRoot, new SyncProgress<GameInstaller.Progress>((GameInstaller.Progress p) =>
				{
					Progress(p.Share * (LauncherEnvironment.IsNative ? 1.0 : 0.6), Plain(p.Stage));
				})).GetAwaiter().GetResult();
				Say("Game files " + result);
			}
			if (LauncherEnvironment.IsNative)
			{
				WriteMarker(installRoot, null);
				Progress(1.0, "Ready to play");
				return 0;
			}
			Progress(0.6, "Checking the game's content");
			UpdateManifest result2 = UpdateService.FetchAsync().GetAwaiter().GetResult();
			ContentInfo contentInfo = result2?.Content;
			if ((object)contentInfo != null)
			{
				SyncProgress<ContentService.Progress> progress = new SyncProgress<ContentService.Progress>((ContentService.Progress p) =>
				{
					Progress(0.6 + p.Share * 0.39, Plain(p.Stage));
				});
				string root = installRoot;
				ContentService.Result result3 = ContentService.InstallAsync(contentInfo, progress, default, root).GetAwaiter().GetResult();
				Say($"Content {contentInfo.Version}: {result3.PartsChecked} parts checked, {result3.PartsDownloaded} downloaded, {result3.FilesWritten} files written");
			}
			else
			{
				if (!ContentService.IsReady(installRoot))
				{
					string lastCheckError = UpdateService.LastCheckError;
					Say("The game's content (music and interface art) could not be downloaded" + ((lastCheckError != null) ? (": " + lastCheckError) : "") + ".");
					Say("Check your internet connection, then press Set Up again.");
					return 4;
				}
				string lastCheckError2 = UpdateService.LastCheckError;
				Say("Could not check for new game content" + ((lastCheckError2 != null) ? (" (" + lastCheckError2 + ")") : "") + ": the content already here is kept.");
			}
			WriteMarker(installRoot, result2?.Content?.Version);
			Progress(1.0, "Ready to play");
			return 0;
		}
		catch (Exception ex)
		{
			if (ex is InvalidDataException)
			{
				Say((LauncherEnvironment.IsNative ? "wrong-input game " : "") + ex.Message.ReplaceLineEndings(" "));  // RecompLauncher then asks for the disc again
				return 2;
			}
			Say(ex.GetType().Name + ": " + ex.Message);
			Say(Reason(ex));
			return 1;
		}
		void Progress(double share, string text2)
		{
			share = Math.Clamp(share, 0.0, 1.0);
			if (!(text2 == lastText) || !(share - lastShare < 0.005) || !(share < 1.0))
			{
				lastShare = share;
				lastText = text2;
				Say($"progress {share:0.000} {text2}");
			}
		}
		void Say(string line)
		{
			output.WriteLine(line);
		}
	}

	private static string Reason(Exception error)
	{
		if (!(error is UnauthorizedAccessException))
		{
			if (!(error is IOException ex))
			{
				if (error is HttpRequestException || error is TaskCanceledException)
				{
					return "The download stopped (connection lost or too slow). Press Set Up again: what was already downloaded is kept.";
				}
			}
			else
			{
				if (ex.HResult == -2147024784)
				{
					return ex.Message + " Free some space, then press Set Up again.";
				}
				int hResult = ex.HResult;
				if ((uint)(hResult - -2147024864) <= 1u)
				{
					return "A game file is open in another program (the game, an antivirus scan). Close it, then press Set Up again.";
				}
			}
			return error.Message;
		}
		if (!OperatingSystem.IsWindows())
		{
			return "The setup may not write into the game's folder: " + error.Message;
		}
		return "Windows did not let the setup write into the game's folder (a protected folder, or an antivirus). Move the game to a library folder such as C:\\Games, then press Set Up again.";
	}

	private static string? GameArgument(string[] args)
	{
		for (int i = 0; i < args.Length; i++)
		{
			if (args[i].StartsWith("--game=", StringComparison.OrdinalIgnoreCase))
			{
				string text = args[i].Substring("--game=".Length);
				if (text == null || text.Length <= 0)
				{
					return null;
				}
				return text;
			}
			if (args[i].Equals("--game", StringComparison.OrdinalIgnoreCase) && i + 1 < args.Length)
			{
				return args[i + 1];
			}
		}
		return null;
	}

	private static void WriteMarker(string root, string? contentVersion)
	{
		string path = MarkerPath(root);
		Directory.CreateDirectory(Path.GetDirectoryName(path));
		File.WriteAllText(path, JsonSerializer.Serialize(new
		{
			launcher = UpdateService.CurrentVersion.ToString(3),
			content = (contentVersion ?? ""),
			prepared = DateTime.UtcNow.ToString("u")
		}), new UTF8Encoding(encoderShouldEmitUTF8Identifier: false));
	}

	private static string Plain(string stage)
	{
		return stage.TrimEnd(new char[3] { '…', '.', ' ' });
	}
}
