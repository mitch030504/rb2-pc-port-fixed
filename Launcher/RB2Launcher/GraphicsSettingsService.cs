using System;
using System.IO;
using System.Text;

namespace RB2Launcher;

public sealed class GraphicsSettingsService
{
	public string ConfigPath { get; }

	public string LastGoodPath { get; }

	public string DiagnosticsPath { get; }

	public bool ConfigExists => File.Exists(ConfigPath);

	public GraphicsSettingsService(string? root = null)
	{
		string path = root ?? LauncherEnvironment.InstallRoot;
		ConfigPath = Path.Combine(path, "Config", "Graphics.ini");
		LastGoodPath = Path.Combine(path, "Config", "Graphics.last-good.ini");
		DiagnosticsPath = Path.Combine(path, "Config", "Diagnostics.ini");
	}

	public LauncherSettings Load()
	{
		LauncherSettings launcherSettings = new LauncherSettings
		{
			DiagnosticLog = LoadDiagnosticLog()
		};
		if (!File.Exists(ConfigPath))
		{
			return launcherSettings;
		}
		foreach (string item in File.ReadLines(ConfigPath))
		{
			string text = item.Trim();
			if (text.Length == 0 || text.StartsWith('#') || text.StartsWith('['))
			{
				continue;
			}
			int num = text.IndexOf('=');
			if (num <= 0)
			{
				continue;
			}
			string text2 = text.Substring(0, num).Trim();
			string text3 = text.Substring(num + 1).Trim();
			switch (text2)
			{
			case "display":
			{
				if (int.TryParse(text3, out var result8))
				{
					launcherSettings.DisplayIndex = Math.Max(0, result8);
				}
				break;
			}
			case "display_mode":
			{
				if (Enum.TryParse<LauncherDisplayMode>(text3, ignoreCase: true, out var result3))
				{
					launcherSettings.DisplayMode = result3;
				}
				break;
			}
			case "window_width":
			{
				if (uint.TryParse(text3, out var result5))
				{
					launcherSettings.WindowWidth = result5;
				}
				break;
			}
			case "window_height":
			{
				if (uint.TryParse(text3, out var result2))
				{
					launcherSettings.WindowHeight = result2;
				}
				break;
			}
			case "internal_width":
			{
				if (uint.TryParse(text3, out var result7))
				{
					launcherSettings.InternalWidth = result7;
				}
				break;
			}
			case "internal_height":
			{
				if (uint.TryParse(text3, out var result4))
				{
					launcherSettings.InternalHeight = result4;
				}
				break;
			}
			case "vsync":
			{
				if (bool.TryParse(text3, out var result6))
				{
					launcherSettings.VSync = result6;
				}
				break;
			}
			case "msaa":
			{
				if (uint.TryParse(text3, out var result))
				{
					LauncherSettings launcherSettings2 = launcherSettings;
					bool flag = ((result == 2 || result == 4 || result == 8) ? true : false);
					launcherSettings2.Msaa = ((!flag) ? 1u : result);
				}
				break;
			}
			}
		}
		return launcherSettings;
	}

	public void Save(LauncherSettings settings)
	{
		Directory.CreateDirectory(Path.GetDirectoryName(ConfigPath));
		if (File.Exists(ConfigPath))
		{
			File.Copy(ConfigPath, LastGoodPath, overwrite: true);
		}
		StringBuilder stringBuilder = new StringBuilder().AppendLine("# Dragon Ball: Raging Blast 2 - PC graphics settings").AppendLine("[graphics]").AppendLine("schema_version=1");
		StringBuilder.AppendInterpolatedStringHandler handler = new StringBuilder.AppendInterpolatedStringHandler(8, 1, stringBuilder);
		handler.AppendLiteral("display=");
		handler.AppendFormatted(settings.DisplayIndex);
		StringBuilder stringBuilder2 = stringBuilder.AppendLine(ref handler);
		StringBuilder.AppendInterpolatedStringHandler handler2 = new StringBuilder.AppendInterpolatedStringHandler(13, 1, stringBuilder2);
		handler2.AppendLiteral("display_mode=");
		handler2.AppendFormatted(settings.DisplayMode);
		StringBuilder stringBuilder3 = stringBuilder2.AppendLine(ref handler2);
		StringBuilder.AppendInterpolatedStringHandler handler3 = new StringBuilder.AppendInterpolatedStringHandler(13, 1, stringBuilder3);
		handler3.AppendLiteral("window_width=");
		handler3.AppendFormatted(settings.WindowWidth);
		StringBuilder stringBuilder4 = stringBuilder3.AppendLine(ref handler3);
		StringBuilder.AppendInterpolatedStringHandler handler4 = new StringBuilder.AppendInterpolatedStringHandler(14, 1, stringBuilder4);
		handler4.AppendLiteral("window_height=");
		handler4.AppendFormatted(settings.WindowHeight);
		StringBuilder stringBuilder5 = stringBuilder4.AppendLine(ref handler4);
		StringBuilder.AppendInterpolatedStringHandler handler5 = new StringBuilder.AppendInterpolatedStringHandler(15, 1, stringBuilder5);
		handler5.AppendLiteral("internal_width=");
		handler5.AppendFormatted(settings.InternalWidth);
		StringBuilder stringBuilder6 = stringBuilder5.AppendLine(ref handler5);
		StringBuilder.AppendInterpolatedStringHandler handler6 = new StringBuilder.AppendInterpolatedStringHandler(16, 1, stringBuilder6);
		handler6.AppendLiteral("internal_height=");
		handler6.AppendFormatted(settings.InternalHeight);
		StringBuilder stringBuilder7 = stringBuilder6.AppendLine(ref handler6);
		StringBuilder.AppendInterpolatedStringHandler handler7 = new StringBuilder.AppendInterpolatedStringHandler(6, 1, stringBuilder7);
		handler7.AppendLiteral("vsync=");
		handler7.AppendFormatted(settings.VSync.ToString().ToLowerInvariant());
		StringBuilder stringBuilder8 = stringBuilder7.AppendLine(ref handler7);
		StringBuilder stringBuilder9 = stringBuilder8;
		StringBuilder.AppendInterpolatedStringHandler handler8 = new StringBuilder.AppendInterpolatedStringHandler(5, 1, stringBuilder8);
		handler8.AppendLiteral("msaa=");
		handler8.AppendFormatted((settings.Msaa > 1) ? settings.Msaa : 0u);
		StringBuilder stringBuilder10 = stringBuilder9.AppendLine(ref handler8);
		WriteAtomic(ConfigPath, stringBuilder10.ToString());
		string diagnosticsPath = DiagnosticsPath;
		stringBuilder8 = new StringBuilder().AppendLine("# Dragon Ball: Raging Blast 2 - diagnostics").AppendLine("# logging=true writes Logs/Raging Blast 2.log (personal paths and names are removed).").AppendLine("[diagnostics]");
		StringBuilder stringBuilder11 = stringBuilder8;
		handler = new StringBuilder.AppendInterpolatedStringHandler(8, 1, stringBuilder8);
		handler.AppendLiteral("logging=");
		handler.AppendFormatted(settings.DiagnosticLog.ToString().ToLowerInvariant());
		WriteAtomic(diagnosticsPath, stringBuilder11.AppendLine(ref handler).ToString());
	}

	private bool LoadDiagnosticLog()
	{
		if (!File.Exists(DiagnosticsPath))
		{
			return true;
		}
		bool flag = false;
		foreach (string item in File.ReadLines(DiagnosticsPath))
		{
			string text = item.Trim();
			if (text.StartsWith('['))
			{
				flag = text.Equals("[diagnostics]", StringComparison.OrdinalIgnoreCase);
				continue;
			}
			int num = text.IndexOf('=');
			if (!flag || num <= 0 || !text.Substring(0, num).Trim().Equals("logging", StringComparison.OrdinalIgnoreCase))
			{
				continue;
			}
			string text2 = text.Substring(num + 1).Trim();
			return text2.Equals("true", StringComparison.OrdinalIgnoreCase) || text2 == "1" || text2.Equals("yes", StringComparison.OrdinalIgnoreCase);
		}
		return false;
	}

	private static void WriteAtomic(string path, string text)
	{
		string text2 = path + ".tmp";
		File.WriteAllText(text2, text, new UTF8Encoding(encoderShouldEmitUTF8Identifier: false));
		File.Move(text2, path, overwrite: true);
	}
}
