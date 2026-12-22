using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Linq;
using System.Text;

namespace RB2ModCore;

/// <summary>Host differences between Windows and a native Linux build. Not in the original source.</summary>
public static class HostShell
{
	/// <summary>Starts a Windows program: directly on Windows, else through RB2_RUNNER, umu-run or wine.</summary>
	public static ProcessStartInfo WindowsProgram(string exe, string workingDirectory)
	{
		ProcessStartInfo info = new ProcessStartInfo { WorkingDirectory = workingDirectory, UseShellExecute = false };
		if (OperatingSystem.IsWindows())
		{
			info.FileName = exe;
			return info;
		}
		string? chosen = Environment.GetEnvironmentVariable("RB2_RUNNER");
		info.FileName = !string.IsNullOrWhiteSpace(chosen) ? chosen : OnPath("umu-run") ? "umu-run" : "wine";
		info.ArgumentList.Add(exe);
		return info;
	}

	/// <summary>Opens a folder, or the folder holding a file.</summary>
	public static ProcessStartInfo ShowPath(string path)
	{
		bool folder = Directory.Exists(path);
		if (OperatingSystem.IsWindows())
		{
			return new ProcessStartInfo("explorer.exe", folder ? $"\"{path}\"" : $"/select,\"{path}\"") { UseShellExecute = true };
		}
		ProcessStartInfo info = new ProcessStartInfo("xdg-open") { UseShellExecute = false };
		info.ArgumentList.Add(folder ? path : Path.GetDirectoryName(path)!);
		return info;
	}

	/// <summary>
	/// True if a Windows program of this name runs under Wine or Proton. Its process is Wine's own binary,
	/// so the name has to come from the command line.
	/// </summary>
	public static bool RunsUnderWine(string exeName)
	{
		if (!OperatingSystem.IsLinux())
		{
			return false;
		}
		foreach (string folder in Directory.EnumerateDirectories("/proc").Where(d => char.IsAsciiDigit(Path.GetFileName(d)[0])))
		{
			try
			{
				string first = Encoding.UTF8.GetString(File.ReadAllBytes(Path.Combine(folder, "cmdline"))).Split('\0')[0];
				if (first.Split('\\', '/')[^1].Equals(exeName, StringComparison.OrdinalIgnoreCase))
				{
					return true;
				}
			}
			catch (Exception ex) when (ex is IOException or UnauthorizedAccessException)
			{
			}
		}
		return false;
	}

	/// <summary>Makes this program the handler for SCHEME: links through a desktop entry.</summary>
	public static void RegisterLinkHandler(string scheme, string title, string program)
	{
		if (!OperatingSystem.IsLinux() || Path.GetFileNameWithoutExtension(program) == "dotnet")
		{
			return;
		}
		string file = $"{scheme}-handler.desktop";
		string folder = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData, Environment.SpecialFolderOption.Create), "applications");
		string text = $"[Desktop Entry]\nType=Application\nName={title}\nExec={QuoteExec(program)} %u\nNoDisplay=true\nMimeType=x-scheme-handler/{scheme};\n";
		string path = Path.Combine(folder, file);
		if (File.Exists(path) && File.ReadAllText(path) == text)
		{
			return;
		}
		Directory.CreateDirectory(folder);
		File.WriteAllText(path, text);
		using Process? process = Process.Start(new ProcessStartInfo("xdg-mime", ["default", file, "x-scheme-handler/" + scheme]) { UseShellExecute = false });
	}

	// Desktop entries escape twice: once for the quoted argument, once for the string value.
	public static string QuoteExec(string program)
	{
		StringBuilder quoted = new StringBuilder("\"");
		foreach (char c in program)
		{
			quoted.Append(c switch { '\\' => "\\\\\\\\", '"' or '`' or '$' => "\\\\" + c, '%' => "%%", _ => c.ToString() });
		}
		return quoted.Append('"').ToString();
	}

	private static bool OnPath(string name)
	{
		return (Environment.GetEnvironmentVariable("PATH") ?? "").Split(Path.PathSeparator).Any(d => d.Length > 0 && File.Exists(Path.Combine(d, name)));
	}
}
