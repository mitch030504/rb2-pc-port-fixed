using RB2ModCore;
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.IO.Compression;
using System.Linq;
using System.Net;
using System.Net.Http;
using System.Net.Http.Headers;
using System.Runtime.InteropServices;
using System.Security.Cryptography;
using System.Text;
using System.Text.Json;
using System.Text.Json.Nodes;
using System.Threading.Tasks;

namespace RB2Launcher;

public static class UpdateService
{
	public const string Repository = "Castlesea/rb2-pc-port";

	private const string PublicKey = "-----BEGIN PUBLIC KEY-----\nMFkwEwYHKoZIzj0CAQYIKoZIzj0DAQcDQgAEK9cmNvLWjmQcnIg6lAqLgmIUmoOH\nhFQRgqMcJTsototpVsoQ0ZUgMU9rVKweX9qbKV+xgqLBShBeu4DjKMh69g==\n-----END PUBLIC KEY-----";

	private const long MaxManifestBytes = 1048576L;

	private const long MaxLauncherBytes = 314572800L;

	private const long MaxPackageBytes = 4294967296L;

	private static readonly string[] ProtectedFolders = new string[5] { "savedata", "config", "modloader", "logs", "backups" };

	public const string FirstBase = "0.9";

	public static Version CurrentVersion => typeof(UpdateService).Assembly.GetName().Version ?? new Version(0, 0);

	public static string FullGamePage => "https://github.com/Castlesea/rb2-pc-port/releases/latest";

	public static string? LastCheckError { get; private set; }

	public static string LastVerifyPath { get; private set; } = "";

	public static bool UpdatedByRecompLauncher { get; } = Environment.GetEnvironmentVariable("RECOMPLAUNCHER") == "1";

	private static string GamePath => Path.Combine(LauncherEnvironment.InstallRoot, "Raging Blast 2.exe");

	private static string InstalledMarker => Path.Combine(LauncherEnvironment.InstallRoot, "Config", "installed_update.txt");

	private static string ReleaseUrl(string asset)
	{
		string environmentVariable = Environment.GetEnvironmentVariable("RB2_UPDATE_BASE_URL");
		if (environmentVariable == null || environmentVariable.Length <= 0)
		{
			return "https://github.com/Castlesea/rb2-pc-port/releases/latest/download/" + asset;
		}
		return environmentVariable.TrimEnd('/') + "/" + asset;
	}

	public static InstalledRelease ReadInstalledRelease(string? root = null)
	{
		string path = Path.Combine(root ?? LauncherEnvironment.InstallRoot, "assets", "release.json");
		try
		{
			if (File.Exists(path) && JsonNode.Parse(File.ReadAllText(path)) is JsonObject jsonObject)
			{
				string text = jsonObject["base"]?.GetValue<string>();
				return new InstalledRelease((text != null && text.Length > 0) ? text : "0.9", jsonObject["version"]?.GetValue<string>());
			}
		}
		catch (Exception ex) when ((ex is IOException || ex is UnauthorizedAccessException || ex is JsonException || ex is InvalidOperationException) ? true : false)
		{
		}
		return new InstalledRelease("0.9", null);
	}

	private static HttpClient NewClient(TimeSpan timeout)
	{
		HttpClient httpClient = new HttpClient(NewHandler());
		httpClient.Timeout = timeout;
		httpClient.DefaultRequestHeaders.UserAgent.ParseAdd("RB2Launcher/" + CurrentVersion.ToString(3));
		return httpClient;
	}

	internal static SocketsHttpHandler NewHandler(bool decompress = true)
	{
		SocketsHttpHandler socketsHttpHandler = new SocketsHttpHandler
		{
			AutomaticDecompression = (decompress ? DecompressionMethods.All : DecompressionMethods.None),
			ConnectTimeout = TimeSpan.FromSeconds(30L)
		};
		if (LauncherEnvironment.IsWine)
		{
			string text = new string[6] { "HTTPS_PROXY", "https_proxy", "HTTP_PROXY", "http_proxy", "ALL_PROXY", "all_proxy" }.Select(Environment.GetEnvironmentVariable).FirstOrDefault((string v) => !string.IsNullOrWhiteSpace(v));
			if (text != null && Uri.TryCreate(text.Contains("://") ? text : ("http://" + text), UriKind.Absolute, out Uri result))
			{
				socketsHttpHandler.Proxy = new WebProxy(result);
			}
			else
			{
				socketsHttpHandler.UseProxy = false;
			}
		}
		return socketsHttpHandler;
	}

	private static async Task<byte[]> ReadLimited(HttpClient client, string url, long limit, IProgress<double>? progress = null)
	{
		using HttpResponseMessage response = await client.GetAsync(url, HttpCompletionOption.ResponseHeadersRead);
		response.EnsureSuccessStatusCode();
		long total = response.Content.Headers.ContentLength ?? (-1);
		if (total > limit)
		{
			throw new InvalidDataException("The download is larger than expected.");
		}
		byte[] result;
		await using (Stream stream = await response.Content.ReadAsStreamAsync())
		{
			using MemoryStream memory = new MemoryStream();
			byte[] buffer = new byte[81920];
			int count;
			while ((count = await stream.ReadAsync(buffer)) > 0)
			{
				memory.Write(buffer, 0, count);
				if (memory.Length > limit)
				{
					throw new InvalidDataException("The download is larger than expected.");
				}
				if (total > 0)
				{
					progress?.Report((double)memory.Length / (double)total);
				}
			}
			result = memory.ToArray();
		}
		return result;
	}

	/// <summary>The releases of this port. The addresses of Castlesea above are for a folder with the original port's program only.</summary>
	public const string NativeRepository = "mitch030504/rb2-pc-port-fixed";

	public sealed record NativeRelease(Version Version, string Page);

	/// <summary>The newest release if it is newer than this one. Else null, with LastCheckError set when the check failed.</summary>
	public static async Task<NativeRelease?> FindNativeUpdateAsync()
	{
		LastCheckError = null;
		try
		{
			using HttpClient client = NewClient(TimeSpan.FromSeconds(12));
			return ParseNativeRelease(await ReadLimited(client, "https://api.github.com/repos/" + NativeRepository + "/releases/latest", MaxManifestBytes), CurrentVersion);
		}
		catch (HttpRequestException error) when (error.StatusCode == HttpStatusCode.NotFound)
		{
			return null;  // no release yet
		}
		catch (Exception error)
		{
			LastCheckError = Describe(error);
			return null;
		}
	}

	internal static NativeRelease? ParseNativeRelease(byte[] json, Version current)
	{
		string tag = JsonNode.Parse(json)?["tag_name"]?.GetValue<string>() ?? "";
		if (!Version.TryParse(tag.TrimStart('v'), out Version? found) || found <= new Version(current.ToString(Math.Max(2, tag.Split('.').Length))))
		{
			return null;
		}
		return new NativeRelease(found, "https://github.com/" + NativeRepository + "/releases/tag/" + Uri.EscapeDataString(tag));
	}

	public static async Task<UpdateManifest?> FetchAsync()
	{
		LastCheckError = null;
		try
		{
			using HttpClient client = NewClient(TimeSpan.FromSeconds(LauncherEnvironment.IsWine ? 25 : 12));
			byte[] json = await ReadLimited(client, ReleaseUrl("version.json"), 1048576L);
			if (!Verify(json, await ReadLimited(client, ReleaseUrl("version.json.sig"), 4096L)))
			{
				LastCheckError = "the update list's signature did not match";
				return null;
			}
			return Parse(json, ReadInstalledRelease().Base);
		}
		catch (Exception error)
		{
			LastCheckError = Describe(error);
			return null;
		}
	}

	private static string Describe(Exception error)
	{
		Exception ex = error;
		while (true)
		{
			Exception innerException = ex.InnerException;
			if (innerException == null)
			{
				break;
			}
			ex = innerException;
		}
		string text = ((error is TaskCanceledException) ? "the connection timed out" : ex.Message.Trim().TrimEnd('.'));
		if (text.Length <= 140)
		{
			return text;
		}
		return text.Substring(0, 140) + "…";
	}

	private static bool Verify(byte[] data, byte[] signature)
	{
		if (Environment.GetEnvironmentVariable("RB2_UPDATE_MANAGED_VERIFY") != "1")
		{
			try
			{
				using ECDsa eCDsa = ECDsa.Create();
				eCDsa.ImportFromPem("-----BEGIN PUBLIC KEY-----\nMFkwEwYHKoZIzj0CAQYIKoZIzj0DAQcDQgAEK9cmNvLWjmQcnIg6lAqLgmIUmoOH\nhFQRgqMcJTsototpVsoQ0ZUgMU9rVKweX9qbKV+xgqLBShBeu4DjKMh69g==\n-----END PUBLIC KEY-----");
				LastVerifyPath = "system";
				return eCDsa.VerifyData(data, signature, HashAlgorithmName.SHA256);
			}
			catch (Exception ex) when ((ex is CryptographicException || ex is PlatformNotSupportedException || ex is NotSupportedException || ex is ArgumentException || ex is EntryPointNotFoundException || ex is DllNotFoundException) ? true : false)
			{
			}
		}
		LastVerifyPath = "managed";
		return P256Verifier.Verify("-----BEGIN PUBLIC KEY-----\nMFkwEwYHKoZIzj0CAQYIKoZIzj0DAQcDQgAEK9cmNvLWjmQcnIg6lAqLgmIUmoOH\nhFQRgqMcJTsototpVsoQ0ZUgMU9rVKweX9qbKV+xgqLBShBeu4DjKMh69g==\n-----END PUBLIC KEY-----", data, signature);
	}

	public static int VerifyTest(string listPath, string signaturePath, string report)
	{
		byte[] array = File.ReadAllBytes(listPath);
		byte[] array2 = File.ReadAllBytes(signaturePath);
		byte[] array3 = (byte[])array.Clone();
		array3[array3.Length / 2] ^= 1;
		byte[] array4 = (byte[])array2.Clone();
		array4[5] ^= 1;
		bool flag;
		using (ECDsa eCDsa = ECDsa.Create())
		{
			eCDsa.ImportFromPem("-----BEGIN PUBLIC KEY-----\nMFkwEwYHKoZIzj0CAQYIKoZIzj0DAQcDQgAEK9cmNvLWjmQcnIg6lAqLgmIUmoOH\nhFQRgqMcJTsototpVsoQ0ZUgMU9rVKweX9qbKV+xgqLBShBeu4DjKMh69g==\n-----END PUBLIC KEY-----");
			flag = eCDsa.VerifyData(array, array2, HashAlgorithmName.SHA256);
		}
		Stopwatch stopwatch = Stopwatch.StartNew();
		bool flag2 = P256Verifier.Verify("-----BEGIN PUBLIC KEY-----\nMFkwEwYHKoZIzj0CAQYIKoZIzj0DAQcDQgAEK9cmNvLWjmQcnIg6lAqLgmIUmoOH\nhFQRgqMcJTsototpVsoQ0ZUgMU9rVKweX9qbKV+xgqLBShBeu4DjKMh69g==\n-----END PUBLIC KEY-----", array, array2);
		long elapsedMilliseconds = stopwatch.ElapsedMilliseconds;
		List<string> list = new List<string>
		{
			$"system verify: {flag}",
			$"managed verify: {flag2} ({elapsedMilliseconds} ms)",
			$"managed, tampered list: {P256Verifier.Verify("-----BEGIN PUBLIC KEY-----\nMFkwEwYHKoZIzj0CAQYIKoZIzj0DAQcDQgAEK9cmNvLWjmQcnIg6lAqLgmIUmoOH\nhFQRgqMcJTsototpVsoQ0ZUgMU9rVKweX9qbKV+xgqLBShBeu4DjKMh69g==\n-----END PUBLIC KEY-----", array3, array2)}",
			$"managed, tampered signature: {P256Verifier.Verify("-----BEGIN PUBLIC KEY-----\nMFkwEwYHKoZIzj0CAQYIKoZIzj0DAQcDQgAEK9cmNvLWjmQcnIg6lAqLgmIUmoOH\nhFQRgqMcJTsototpVsoQ0ZUgMU9rVKweX9qbKV+xgqLBShBeu4DjKMh69g==\n-----END PUBLIC KEY-----", array, array4)}",
			$"managed SHA-256 matches the system's: {P256Verifier.HashSelfCheck()}"
		};
		File.WriteAllLines(report, list);
		if (!(flag & flag2) || list[2].EndsWith("True") || list[3].EndsWith("True") || !list[4].EndsWith("True"))
		{
			return 1;
		}
		return 0;
	}

	public static UpdateManifest Parse(byte[] json, string installedBase)
	{
		JsonNode jsonNode = JsonNode.Parse(json);
		JsonNode jsonNode2 = jsonNode["launcher"];
		GameUpdate game = null;
		JsonNode jsonNode3 = jsonNode["game"];
		if (jsonNode3 != null)
		{
			string value = jsonNode3["version"].GetValue<string>();
			string value2 = jsonNode3["exe_sha256"].GetValue<string>();
			string text = jsonNode3["full_url"]?.GetValue<string>();
			string text2 = ((text != null && text.Length > 0) ? text : null);
			List<JsonNode> list;
			if (!(jsonNode3["packages"] is JsonArray { Count: >0 } jsonArray))
			{
				int num = 1;
				list = new List<JsonNode>(num);
				CollectionsMarshal.SetCount(list, num);
				CollectionsMarshal.AsSpan(list)[0] = jsonNode3;
			}
			else
			{
				list = jsonArray.OfType<JsonNode>().ToList();
			}
			List<string> knownZips = list.Select((JsonNode p) => p["zip_sha256"].GetValue<string>()).ToList();
			JsonNode jsonNode4 = list.FirstOrDefault((JsonNode p) => BaseOf(p).Equals(installedBase, StringComparison.OrdinalIgnoreCase));
			game = ((jsonNode4 != null) ? new GameUpdate(value, value2, jsonNode4["zip"].GetValue<string>(), jsonNode4["zip_sha256"].GetValue<string>(), jsonNode4["url"].GetValue<string>(), jsonNode4["delete"]?.AsArray().Select((JsonNode n) => n.GetValue<string>()).ToList() ?? new List<string>(), jsonNode4["config"]?.AsArray().Select((JsonNode n) => new ConfigLine(n["file"].GetValue<string>(), n["section"]?.GetValue<string>() ?? "", n["key"].GetValue<string>(), n["value"].GetValue<string>())).ToList() ?? new List<ConfigLine>())
			{
				Base = BaseOf(jsonNode4),
				FullUrl = text2,
				KnownZips = knownZips
			} : new GameUpdate(value, value2, "", "", text2 ?? FullGamePage, Array.Empty<string>(), Array.Empty<ConfigLine>())
			{
				Base = installedBase,
				NeedsFullDownload = true,
				FullUrl = text2,
				KnownZips = knownZips
			});
		}
		List<string> notes = jsonNode["notes"]?.AsArray().Select((JsonNode n) => n.GetValue<string>()).ToList() ?? new List<string>();
		return new UpdateManifest(new LauncherUpdate(Version.Parse(jsonNode2["version"].GetValue<string>()), jsonNode2["asset"].GetValue<string>(), jsonNode2["sha256"].GetValue<string>()), game, notes)
		{
			Content = ContentService.Parse(jsonNode["content"])
		};
		static string BaseOf(JsonNode package)
		{
			string text3 = package["base"]?.GetValue<string>();
			if (text3 == null || text3.Length <= 0)
			{
				return "0.9";
			}
			return text3;
		}
	}

	public static bool LauncherIsOld(UpdateManifest manifest)
	{
		return false;  // that list has the original port's launcher, which must never replace this one
	}

	private static string Sha256Hex(byte[] data)
	{
		return Convert.ToHexString(SHA256.HashData(data));
	}

	private static async Task<string> Sha256Hex(string path)
	{
		string result;
		await using (FileStream stream = new FileStream(path, FileMode.Open, FileAccess.Read, FileShare.ReadWrite, 1048576, useAsync: true))
		{
			result = Convert.ToHexString(await SHA256.HashDataAsync(stream));
		}
		return result;
	}

	public static async Task<bool> GameIsOld(UpdateManifest manifest)
	{
		if (!UpdatedByRecompLauncher)
		{
			GameUpdate game = manifest.Game;
			if ((object)game != null && File.Exists(GamePath))
			{
				try
				{
					if (!(await Sha256Hex(GamePath)).Equals(game.ExeSha256, StringComparison.OrdinalIgnoreCase))
					{
						return true;
					}
					string version = ReadInstalledRelease().Version;
					if (version != null && version.Equals(game.Version, StringComparison.OrdinalIgnoreCase))
					{
						return false;
					}
					if (!File.Exists(InstalledMarker))
					{
						return true;
					}
					string text = File.ReadAllText(InstalledMarker).Trim();
					return !text.Equals(game.ZipSha256, StringComparison.OrdinalIgnoreCase) && !game.KnownZips.Contains(text, StringComparer.OrdinalIgnoreCase);
				}
				catch (IOException)
				{
					return false;
				}
			}
		}
		return false;
	}

	public static void CleanUpOldLauncher()
	{
		try
		{
			string processPath = Environment.ProcessPath;
			if (processPath != null && File.Exists(processPath + ".old"))
			{
				File.Delete(processPath + ".old");
			}
		}
		catch (Exception ex) when ((ex is IOException || ex is UnauthorizedAccessException) ? true : false)
		{
		}
	}

	public static async Task InstallLauncherAsync(UpdateManifest manifest, IProgress<double> progress)
	{
		string own = Environment.ProcessPath ?? throw new InvalidOperationException("The launcher's own path is unknown.");
		using HttpClient client = NewClient(TimeSpan.FromMinutes(10L));
		byte[] array = await ReadLimited(client, ReleaseUrl(manifest.Launcher.Asset), 314572800L, progress);
		if (!Sha256Hex(array).Equals(manifest.Launcher.Sha256, StringComparison.OrdinalIgnoreCase))
		{
			throw new InvalidDataException("The downloaded launcher failed its check, so it was not installed.");
		}
		string fresh = own + ".new";
		await File.WriteAllBytesAsync(fresh, array);
		string text = own + ".old";
		if (File.Exists(text))
		{
			File.Delete(text);
		}
		File.Move(own, text);
		try
		{
			File.Move(fresh, own);
		}
		catch
		{
			File.Move(text, own);
			throw;
		}
		Process.Start(new ProcessStartInfo(own)
		{
			WorkingDirectory = Path.GetDirectoryName(own),
			UseShellExecute = false,
			Arguments = "--just-updated"
		});
	}

	public static string ExplainUpdateError(Exception error, string step)
	{
		string value = Environment.NewLine + Environment.NewLine;
		if (error is UnauthorizedAccessException && !OperatingSystem.IsWindows())
		{
			return $"The launcher may not write into its own folder. Move it to a folder of your own.{value}({error.Message})";
		}
		if (!(error is UnauthorizedAccessException))
		{
			if (!(error is IOException { HResult: var hResult } ex))
			{
				if ((error is HttpRequestException || error is TaskCanceledException) && step == "download")
				{
					return "The download stopped (connection lost or too slow). Check the connection and try again, or press " + $"Download to get the file with the browser.{value}({error.Message})";
				}
			}
			else
			{
				if ((hResult == -2147024857 || hResult == -2147024784) ? true : false)
				{
					return "There is not enough free disk space. The update needs about 1.5 GB free (the download, then the replaced files kept in Backups).";
				}
				int hResult2 = ex.HResult;
				if ((uint)(hResult2 - -2147024864) <= 1u)
				{
					return "A game file is open in another program (the game, an antivirus scan, an editor). Close it and try " + $"again.{value}({error.Message})";
				}
			}
			return error.Message;
		}
		return "Windows did not let the launcher write into the game folder. This happens in protected folders (Program Files, or Documents / Desktop with Windows Security's controlled folder access) or when an antivirus blocks it. Move the game to a folder such as C:\\Games, or allow the launcher in Windows " + $"Security.{value}({error.Message})";
	}

	public static void LogInstall(string result)
	{
		try
		{
			string text = Path.Combine(LauncherEnvironment.InstallRoot, "Logs");
			Directory.CreateDirectory(text);
			File.AppendAllText(Path.Combine(text, "Launcher.log"), $"[{DateTime.Now:yyyy-MM-dd HH:mm:ss}] launcher {CurrentVersion.ToString(3)}: game {result}{Environment.NewLine}");
		}
		catch (Exception ex) when ((ex is IOException || ex is UnauthorizedAccessException) ? true : false)
		{
		}
	}

	public static void LogUpdateError(string what, string step, Exception error)
	{
		try
		{
			string text = Path.Combine(LauncherEnvironment.InstallRoot, "Logs");
			Directory.CreateDirectory(text);
			string text2 = $"[{DateTime.Now:yyyy-MM-dd HH:mm:ss}] launcher {CurrentVersion.ToString(3)}: {what} failed at {step}: {error.GetType().Name} 0x{error.HResult:X8}: {error.Message}{Environment.NewLine}    folder: {LauncherEnvironment.InstallRoot}{Environment.NewLine}    {error.StackTrace?.Split(Environment.NewLine).FirstOrDefault()?.Trim()}{Environment.NewLine}";
			string folderPath = Environment.GetFolderPath(Environment.SpecialFolder.UserProfile);
			if (folderPath.Length > 0)
			{
				text2 = text2.Replace(folderPath, "%USERPROFILE%", StringComparison.OrdinalIgnoreCase);
			}
			File.AppendAllText(Path.Combine(text, "Launcher.log"), text2);
		}
		catch (Exception ex) when ((ex is IOException || ex is UnauthorizedAccessException) ? true : false)
		{
		}
	}

	public static async Task<string> DownloadPackageAsync(GameUpdate game, IProgress<double> progress)
	{
		if (game.NeedsFullDownload)
		{
			throw new InvalidOperationException("This game needs the full download: no update package is made for its version any more.");
		}
		using HttpClient client = NewClient(TimeSpan.FromHours(2));
		using HttpResponseMessage response = await client.GetAsync(game.DownloadUrl, HttpCompletionOption.ResponseHeadersRead);
		response.EnsureSuccessStatusCode();
		MediaTypeHeaderValue? contentType = response.Content.Headers.ContentType;
		if (contentType != null && contentType.MediaType?.Contains("html", StringComparison.OrdinalIgnoreCase) == true)
		{
			throw new InvalidDataException("The link opens a page, not the file.");
		}
		long total = response.Content.Headers.ContentLength ?? (-1);
		if (total > 4294967296L)
		{
			throw new InvalidDataException("The download is larger than expected.");
		}
		string file = Path.Combine(Path.GetTempPath(), game.ZipName);
		await using (FileStream target = new FileStream(file, FileMode.Create, FileAccess.Write, FileShare.None, 1048576, useAsync: true))
		{
			await using Stream stream = await response.Content.ReadAsStreamAsync();
			byte[] buffer = new byte[1048576];
			long done = 0L;
			while (true)
			{
				int num;
				int read = (num = await stream.ReadAsync(buffer));
				if (num <= 0)
				{
					break;
				}
				await target.WriteAsync(buffer.AsMemory(0, read));
				done += read;
				if (done > 4294967296L)
				{
					throw new InvalidDataException("The download is larger than expected.");
				}
				if (total > 0)
				{
					progress.Report((double)done / (double)total);
				}
			}
		}
		if ((await Sha256Hex(file)).Equals(game.ZipSha256, StringComparison.OrdinalIgnoreCase))
		{
			return file;
		}
		File.Delete(file);
		throw new InvalidDataException("The downloaded update failed its check, so it was not installed.");
	}

	public static Task<string?> FindDownloadedAsync(GameUpdate game)
	{
		return FindPackageAsync(Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.UserProfile), "Downloads"), game);
	}

	public static async Task<string?> FindPackageAsync(string folder, GameUpdate game)
	{
		if (!Directory.Exists(folder))
		{
			return null;
		}
		foreach (string file in Directory.EnumerateFiles(folder, Path.GetFileNameWithoutExtension(game.ZipName) + "*.zip"))
		{
			try
			{
				if ((await Sha256Hex(file)).Equals(game.ZipSha256, StringComparison.OrdinalIgnoreCase))
				{
					return file;
				}
			}
			catch (Exception ex) when ((ex is IOException || ex is UnauthorizedAccessException) ? true : false)
			{
			}
		}
		return null;
	}

	private static string? SafeTarget(string entry)
	{
		string text = entry.Replace('\\', '/').TrimStart('/');
		if (text.Length == 0 || text.EndsWith('/'))
		{
			return null;
		}
		string[] array = text.Split('/');
		if (array.Any((string p) => ((p == ".." || p == ".") ? true : false) || p.Contains(':')))
		{
			throw new InvalidDataException("The package has an unsafe path: " + entry);
		}
		if (Enumerable.Contains(ProtectedFolders, array[0].ToLowerInvariant()))
		{
			return null;
		}
		if (text.Equals("assets/DB_SAVE", StringComparison.OrdinalIgnoreCase))
		{
			return null;
		}
		if (GameInstaller.IsDiscFile(text))
		{
			return null;
		}
		if (array.Length == 1 && array[0].Equals(Path.GetFileName(Environment.ProcessPath ?? ""), StringComparison.OrdinalIgnoreCase))
		{
			return null;
		}
		return Path.Combine(array);
	}

	public static async Task ApplyGamePackageAsync(string zipPath, GameUpdate game)
	{
		if (game.NeedsFullDownload)
		{
			throw new InvalidOperationException("This game needs the full download: no update package is made for its version any more.");
		}
		if (HostShell.RunsUnderWine(LauncherEnvironment.GameExecutableName) || Process.GetProcessesByName(Path.GetFileNameWithoutExtension("Raging Blast 2.exe")).Length != 0)
		{
			throw new InvalidOperationException("Close the game first, then apply the update.");
		}
		if (!(await Sha256Hex(zipPath)).Equals(game.ZipSha256, StringComparison.OrdinalIgnoreCase))
		{
			throw new InvalidDataException("This file is not the published update: it failed the check, so nothing was changed.");
		}
		await Task.Run(() =>
		{
			string installRoot = LauncherEnvironment.InstallRoot;
			string text = Path.Combine(installRoot, ".update_tmp");
			if (Directory.Exists(text))
			{
				Directory.Delete(text, recursive: true);
			}
			string path = Path.Combine(installRoot, "Backups", $"Update_{DateTime.Now:yyyyMMdd_HHmmss}");
			List<(string, string)> list = new List<(string, string)>();
			List<(string, string)> list2 = new List<(string, string)>();
			try
			{
				using (ZipArchive zipArchive = ZipFile.OpenRead(zipPath))
				{
					foreach (ZipArchiveEntry entry in zipArchive.Entries)
					{
						string text2 = SafeTarget(entry.FullName);
						if (text2 != null)
						{
							string text3 = Path.Combine(text, text2);
							Directory.CreateDirectory(Path.GetDirectoryName(text3));
							entry.ExtractToFile(text3, overwrite: true);
						}
					}
				}
				foreach (string item in Directory.EnumerateFiles(text, "*", SearchOption.AllDirectories))
				{
					string relativePath = Path.GetRelativePath(text, item);
					string text4 = Path.Combine(installRoot, relativePath);
					string text5 = null;
					if (File.Exists(text4))
					{
						text5 = Path.Combine(path, relativePath);
						Directory.CreateDirectory(Path.GetDirectoryName(text5));
						File.Copy(text4, text5, overwrite: true);
					}
					Directory.CreateDirectory(Path.GetDirectoryName(text4));
					list.Add((text4, text5));
					File.Copy(item, text4, overwrite: true);
				}
				foreach (string item2 in game.Delete)
				{
					string text6 = SafeTarget(item2);
					if (text6 != null)
					{
						string text7 = Path.Combine(installRoot, text6);
						if (File.Exists(text7))
						{
							string text8 = Path.Combine(path, text6);
							Directory.CreateDirectory(Path.GetDirectoryName(text8));
							File.Copy(text7, text8, overwrite: true);
							list2.Add((text7, text8));
							File.Delete(text7);
							string directoryName = Path.GetDirectoryName(text7);
							while (directoryName != null && !directoryName.Equals(installRoot, StringComparison.OrdinalIgnoreCase) && !Directory.EnumerateFileSystemEntries(directoryName).Any())
							{
								Directory.Delete(directoryName);
								directoryName = Path.GetDirectoryName(directoryName);
							}
						}
					}
				}
				foreach (ConfigLine item3 in game.Config)
				{
					if (item3.File.IndexOfAny(new char[3] { '/', '\\', ':' }) >= 0 || item3.File.Contains("..") || !item3.File.EndsWith(".ini", StringComparison.OrdinalIgnoreCase))
					{
						throw new InvalidDataException("The update names an unsafe settings file: " + item3.File);
					}
					string text9 = Path.Combine(installRoot, "Config", item3.File);
					if (File.Exists(text9))
					{
						string text10 = File.ReadAllText(text9);
						string text11 = AddMissingKey(text10, item3.Section, item3.Key, item3.Value);
						if (!(text11 == text10))
						{
							string text12 = Path.Combine(path, "Config", item3.File);
							if (!File.Exists(text12))
							{
								Directory.CreateDirectory(Path.GetDirectoryName(text12));
								File.Copy(text9, text12);
							}
							list.Add((text9, text12));
							File.WriteAllText(text9, text11, new UTF8Encoding(encoderShouldEmitUTF8Identifier: false));
						}
					}
				}
				Directory.CreateDirectory(Path.GetDirectoryName(InstalledMarker));
				File.WriteAllText(InstalledMarker, game.ZipSha256);
			}
			catch
			{
				foreach (var (text13, sourceFileName) in list2)
				{
					try
					{
						Directory.CreateDirectory(Path.GetDirectoryName(text13));
						File.Copy(sourceFileName, text13, overwrite: true);
					}
					catch (Exception ex) when ((ex is IOException || ex is UnauthorizedAccessException) ? true : false)
					{
					}
				}
				foreach (var (text14, text15) in list)
				{
					try
					{
						if (text15 != null)
						{
							File.Copy(text15, text14, overwrite: true);
						}
						else if (File.Exists(text14))
						{
							File.Delete(text14);
						}
					}
					catch (Exception ex2) when ((ex2 is IOException || ex2 is UnauthorizedAccessException) ? true : false)
					{
					}
				}
				throw;
			}
			finally
			{
				try
				{
					if (Directory.Exists(text))
					{
						Directory.Delete(text, recursive: true);
					}
				}
				catch (Exception ex3) when ((ex3 is IOException || ex3 is UnauthorizedAccessException) ? true : false)
				{
				}
			}
		});
	}

	public static string AddMissingKey(string text, string section, string key, string value)
	{
		string text2 = (text.Contains("\r\n") ? "\r\n" : "\n");
		List<string> list = text.Split(new string[2] { "\r\n", "\n" }, StringSplitOptions.None).ToList();
		while (list.Count > 0)
		{
			if (list[list.Count - 1].Trim().Length != 0)
			{
				break;
			}
			list.RemoveAt(list.Count - 1);
		}
		int num = 0;
		int num2 = list.Count;
		if (section.Length > 0)
		{
			int num3 = list.FindIndex((string l) => l.Trim().Equals("[" + section + "]", StringComparison.OrdinalIgnoreCase));
			if (num3 < 0)
			{
				if (list.Count > 0)
				{
					list.Add("");
				}
				list.Add("[" + section + "]");
				list.Add(key + "=" + value);
				return string.Join(text2, list) + text2;
			}
			num = num3 + 1;
			int num4 = list.FindIndex(num, (string l) => l.TrimStart().StartsWith('['));
			if (num4 >= 0)
			{
				num2 = num4;
			}
		}
		for (int num5 = num; num5 < num2; num5++)
		{
			string text3 = list[num5].Trim();
			if (!text3.StartsWith(';') && !text3.StartsWith('#'))
			{
				int num6 = text3.IndexOf('=');
				if (num6 > 0 && text3.Substring(0, num6).Trim().Equals(key, StringComparison.OrdinalIgnoreCase))
				{
					return text;
				}
			}
		}
		while (num2 > num && list[num2 - 1].Trim().Length == 0)
		{
			num2--;
		}
		list.Insert(num2, key + "=" + value);
		return string.Join(text2, list) + text2;
	}

	public static int Test(string report, string[] action)
	{
		List<string> list = new List<string>();
		int result = 0;
		try
		{
			UpdateManifest result2 = FetchAsync().GetAwaiter().GetResult();
			InstalledRelease installedRelease = ReadInstalledRelease();
			list.Add("installed: base " + installedRelease.Base + ", version " + (installedRelease.Version ?? "unknown"));
			list.Add(((object)result2 == null) ? ("manifest: none (" + (LastCheckError ?? "missing or bad signature") + ")") : $"manifest: launcher {result2.Launcher.Version}, game {result2.Game?.Version}, {result2.Notes.Count} notes, signature checked by {LastVerifyPath}");
			GameUpdate gameUpdate = result2?.Game;
			if ((object)gameUpdate != null)
			{
				list.Add(gameUpdate.NeedsFullDownload ? ("package: none for base " + gameUpdate.Base + ", full download " + gameUpdate.DownloadUrl) : $"package: {gameUpdate.ZipName} (base {gameUpdate.Base})");
			}
			if ((object)result2 == null)
			{
				result = 2;
			}
			else
			{
				list.Add($"launcher old: {LauncherIsOld(result2)}; game old: {GameIsOld(result2).GetAwaiter().GetResult()}");
				if (action.Length >= 1 && action[0] == "launcher")
				{
					InstallLauncherAsync(result2, new Progress<double>()).GetAwaiter().GetResult();
				}
				if (action.Length >= 2 && action[0] == "game")
				{
					ApplyGamePackageAsync(action[1], result2.Game).GetAwaiter().GetResult();
				}
				if (action.Length >= 1)
				{
					list.Add("applied");
				}
				if (action.Length >= 1)
				{
					list.Add($"game old after: {GameIsOld(result2).GetAwaiter().GetResult()}");
				}
			}
		}
		catch (Exception ex)
		{
			list.Add("FAILED " + ex.GetType().Name + ": " + ex.Message);
			result = 1;
		}
		File.WriteAllLines(report, list);
		return result;
	}

	public static int MakeKeys(string privatePath, string publicPath)
	{
		using ECDsa eCDsa = ECDsa.Create(ECCurve.NamedCurves.nistP256);
		File.WriteAllText(privatePath, eCDsa.ExportPkcs8PrivateKeyPem());
		File.WriteAllText(publicPath, eCDsa.ExportSubjectPublicKeyInfoPem());
		return 0;
	}

	public static int Sign(string privatePath, string file)
	{
		using ECDsa eCDsa = ECDsa.Create();
		eCDsa.ImportFromPem(File.ReadAllText(privatePath));
		File.WriteAllBytes(file + ".sig", eCDsa.SignData(File.ReadAllBytes(file), HashAlgorithmName.SHA256));
		return 0;
	}
}
