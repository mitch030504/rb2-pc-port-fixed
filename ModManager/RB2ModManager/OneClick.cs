using RB2ModCore;
using System;
using System.IO;
using System.IO.Pipes;
using System.Security;
using System.Text.RegularExpressions;
using System.Threading;
using System.Threading.Tasks;
using Avalonia.Threading;
using Microsoft.Win32;

namespace RB2ModManager;

public static class OneClick
{
	public const string Scheme = "rb2mm";

	private const string PipeName = "RB2ModManager.OneClick";

	public static bool IsLink(string text)
	{
		return text.StartsWith("rb2mm:", StringComparison.OrdinalIgnoreCase);
	}

	public static (int Mod, int File)? Parse(string link)
	{
		Match match = Regex.Match(link, "mmdl/(\\d+)(?:\\?[^,]*)?,(\\w+),(\\d+)", RegexOptions.IgnoreCase);
		if (!match.Success || !match.Groups[2].Value.Equals("Mod", StringComparison.OrdinalIgnoreCase))
		{
			return null;
		}
		return (int.Parse(match.Groups[3].Value), int.Parse(match.Groups[1].Value));
	}

	public static void Register()
	{
		if (!OperatingSystem.IsWindows())
		{
			try
			{
				HostShell.RegisterLinkHandler(Scheme, "Raging Blast 2 Mod Manager", Environment.ProcessPath ?? "dotnet");
			}
			catch (Exception ex) when (ex is UnauthorizedAccessException or IOException or System.ComponentModel.Win32Exception)
			{
			}
			return;
		}
		try
		{
			string processPath = Environment.ProcessPath;
			if (processPath == null)
			{
				return;
			}
			string text = "\"" + processPath + "\" \"%1\"";
			using RegistryKey registryKey = Registry.CurrentUser.CreateSubKey("Software\\Classes\\rb2mm");
			using RegistryKey registryKey2 = registryKey.CreateSubKey("shell\\open\\command");
			if (!(registryKey2.GetValue(null) as string == text))
			{
				registryKey.SetValue(null, "URL:Raging Blast 2 Mod Manager");
				registryKey.SetValue("URL Protocol", "");
				using (RegistryKey registryKey3 = registryKey.CreateSubKey("DefaultIcon"))
				{
					registryKey3.SetValue(null, "\"" + processPath + "\",0");
				}
				registryKey2.SetValue(null, text);
			}
		}
		catch (Exception ex) when ((ex is UnauthorizedAccessException || ex is SecurityException || ex is IOException) ? true : false)
		{
		}
	}

	public static bool SendToRunning(string link)
	{
		try
		{
			using NamedPipeClientStream namedPipeClientStream = new NamedPipeClientStream(".", "RB2ModManager.OneClick", PipeDirection.Out);
			namedPipeClientStream.Connect(400);
			using StreamWriter streamWriter = new StreamWriter(namedPipeClientStream);
			streamWriter.WriteLine(link);
			streamWriter.Flush();
			return true;
		}
		catch (Exception ex) when ((ex is TimeoutException || ex is IOException || ex is UnauthorizedAccessException) ? true : false)
		{
			return false;
		}
	}

	public static void Listen(Action<string> received, CancellationToken cancel)
	{
		Task.Run(async () =>
		{
			while (!cancel.IsCancellationRequested)
			{
				try
				{
					await using NamedPipeServerStream server = new NamedPipeServerStream("RB2ModManager.OneClick", PipeDirection.In, 1, PipeTransmissionMode.Byte, PipeOptions.Asynchronous);
					await server.WaitForConnectionAsync(cancel);
					using StreamReader reader = new StreamReader(server);
					string link = await reader.ReadLineAsync(cancel);
					if (link != null && link.Length > 0)
					{
						Dispatcher.UIThread.Post(() =>
						{
							received(link);
						});
					}
				}
				catch (OperationCanceledException)
				{
					break;
				}
				catch (IOException)
				{
					await Task.Delay(500, CancellationToken.None);
				}
			}
		}, CancellationToken.None);
	}
}
