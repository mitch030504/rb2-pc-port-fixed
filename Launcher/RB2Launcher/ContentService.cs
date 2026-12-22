using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.IO.Compression;
using System.Linq;
using System.Net;
using System.Net.Http;
using System.Net.Http.Headers;
using System.Security.Cryptography;
using System.Text.Json;
using System.Text.Json.Nodes;
using System.Threading;
using System.Threading.Tasks;

namespace RB2Launcher;

public static class ContentService
{
	public sealed record Progress(string Stage, double Share);

	private sealed class Record
	{
		public string Version { get; set; } = "";

		public Dictionary<string, string> Parts { get; set; } = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase);

		public bool Complete { get; set; }
	}

	private sealed record ListedFile(string Path, long Size, string Sha256);

	public sealed record Result(int PartsChecked, int PartsDownloaded, long BytesDownloaded, int FilesWritten);

	private const long MaxListBytes = 8388608L;

	private const long MaxPartBytes = 2306867200L;

	private static readonly JsonSerializerOptions JsonOptions = new JsonSerializerOptions
	{
		PropertyNamingPolicy = JsonNamingPolicy.SnakeCaseLower,
		WriteIndented = true
	};

	private static string Root => LauncherEnvironment.InstallRoot;

	internal static TimeSpan IdleLimit { get; set; } = TimeSpan.FromSeconds(60L);

	private static string RecordPath(string root)
	{
		return Path.Combine(root, "assets", "content.json");
	}

	private static string WorkFolder(string root)
	{
		return Path.Combine(root, ".content_tmp");
	}

	public static ContentInfo? Parse(JsonNode? content)
	{
		if (content == null)
		{
			return null;
		}
		JsonNode? jsonNode = content["parts"];
		List<ContentPart> parts = ((jsonNode != null) ? (from p in jsonNode.AsArray().OfType<JsonNode>()
			select new ContentPart(p["name"].GetValue<string>(), p["title"]?.GetValue<string>() ?? p["name"].GetValue<string>(), p["zip"].GetValue<string>(), p["zip_sha256"].GetValue<string>(), p["zip_size"].GetValue<long>(), p["url"].GetValue<string>(), p["list_sha256"].GetValue<string>(), p["list_url"].GetValue<string>(), p["bytes"]?.GetValue<long>() ?? 0, p["count"]?.GetValue<int>() ?? 0)).ToList() : null) ?? new List<ContentPart>();
		return new ContentInfo(content["version"]?.GetValue<string>() ?? "", parts);
	}

	private static Record? ReadRecord(string root)
	{
		try
		{
			string path = RecordPath(root);
			if (!File.Exists(path))
			{
				return null;
			}
			return JsonSerializer.Deserialize<Record>(File.ReadAllText(path), JsonOptions) ?? null;
		}
		catch (Exception ex) when ((ex is IOException || ex is UnauthorizedAccessException || ex is JsonException) ? true : false)
		{
			return null;
		}
	}

	private static void WriteRecord(string root, Record record)
	{
		string text = RecordPath(root);
		Directory.CreateDirectory(Path.GetDirectoryName(text));
		string text2 = text + ".part";
		File.WriteAllText(text2, JsonSerializer.Serialize(record, JsonOptions));
		File.Move(text2, text, overwrite: true);
	}

	public static bool IsReady(string? root = null)
	{
		if (root == null)
		{
			root = Root;
		}
		if (RB2ModCore.NativeGame.Program(root) != null)
		{
			return true;  // it has no use for the original port's download
		}
		Record record = ReadRecord(root);
		if (record != null)
		{
			return record.Complete;
		}
		string path = Path.Combine(root, "content", "rb1", "characters");
		if (Directory.Exists(path))
		{
			return Directory.EnumerateFileSystemEntries(path).Any();
		}
		return false;
	}

	public static IReadOnlyList<ContentPart> Outdated(ContentInfo info, string? root = null)
	{
		Record record = ReadRecord(root ?? Root);
		return info.Parts.Where((ContentPart p) => record == null || !record.Parts.TryGetValue(p.Name, out string value) || !value.Equals(p.ListSha256, StringComparison.OrdinalIgnoreCase)).ToList();
	}

	public static Task<Result> InstallAsync(ContentInfo info, IProgress<Progress>? progress = null, CancellationToken cancel = default(CancellationToken), string? root = null)
	{
		return Task.Run(() => Install(info, root ?? Root, progress, cancel), cancel);
	}

	private static Result Install(ContentInfo info, string root, IProgress<Progress>? progress, CancellationToken cancel)
	{
		Record record = ReadRecord(root) ?? new Record();
		record.Version = info.Version;
		record.Complete = false;
		foreach (string item in record.Parts.Keys.Where((string n) => info.Parts.All((ContentPart p) => !p.Name.Equals(n, StringComparison.OrdinalIgnoreCase))).ToList())
		{
			record.Parts.Remove(item);
		}
		IReadOnlyList<ContentPart> readOnlyList = Outdated(info, root);
		if (readOnlyList.Count > 0)
		{
			WriteRecord(root, record);
		}
		using HttpClient client = NewClient();
		int num = 0;
		int num2 = 0;
		long num3 = 0L;
		long total = Math.Max(1L, readOnlyList.Sum((ContentPart p) => p.Bytes + p.ZipSize));
		long num4 = 0L;
		foreach (ContentPart part in readOnlyList)
		{
			cancel.ThrowIfCancellationRequested();
			progress?.Report(new Progress("Checking " + part.Title + "…", (double)num4 / (double)total));
			List<ListedFile> list = DownloadList(client, part);
			List<ListedFile> list2 = new List<ListedFile>();
			long num5 = 0L;
			long num6 = 0L;
			foreach (ListedFile item2 in list)
			{
				cancel.ThrowIfCancellationRequested();
				string text = TargetPath(root, item2.Path);
				if (!File.Exists(text) || new FileInfo(text).Length != item2.Size || !Sha256File(text).Equals(item2.Sha256, StringComparison.OrdinalIgnoreCase))
				{
					list2.Add(item2);
				}
				num5 += item2.Size;
				if (num5 - num6 > 134217728)
				{
					num6 = num5;
					progress?.Report(new Progress("Checking " + part.Title + "…", (double)(num4 + num5) / (double)total));
				}
			}
			num4 += part.Bytes;
			if (list2.Count > 0)
			{
				long num7 = part.ZipSize + list2.Sum((ListedFile f) => f.Size) + 67108864;
				long? num8 = FreeSpace(root);
				if (num8.HasValue)
				{
					long valueOrDefault = num8.GetValueOrDefault();
					if (valueOrDefault < num7)
					{
						throw new IOException($"Not enough free disk space for {part.Title}: it needs {num7 / 1048576} MB, {valueOrDefault / 1048576} MB are free.", -2147024784);
					}
				}
				string text2 = Path.Combine(WorkFolder(root), part.Zip);
				long zipStart = num4;
				num3 += Download(client, part, text2, cancel, (long got) =>
				{
					progress?.Report(new Progress("Downloading " + part.Title + "…", (double)(zipStart + got) / (double)total));
				});
				progress?.Report(new Progress("Installing " + part.Title + "…", (double)(num4 + part.ZipSize) / (double)total));
				num2 += Extract(text2, root, list2, cancel);
				TryDelete(text2);
				num++;
			}
			num4 += part.ZipSize;
			record.Parts[part.Name] = part.ListSha256;
			WriteRecord(root, record);
		}
		record.Complete = true;
		WriteRecord(root, record);
		try
		{
			if (Directory.Exists(WorkFolder(root)) && !Directory.EnumerateFileSystemEntries(WorkFolder(root)).Any())
			{
				Directory.Delete(WorkFolder(root));
			}
		}
		catch (Exception ex) when ((ex is IOException || ex is UnauthorizedAccessException) ? true : false)
		{
		}
		progress?.Report(new Progress("Game content ready", 1.0));
		return new Result(readOnlyList.Count, num, num3, num2);
	}

	private static HttpClient NewClient()
	{
		HttpClient httpClient = new HttpClient(UpdateService.NewHandler(decompress: false));
		httpClient.Timeout = TimeSpan.FromMinutes(2L);
		httpClient.DefaultRequestHeaders.UserAgent.ParseAdd("RB2Launcher/" + UpdateService.CurrentVersion.ToString(3));
		return httpClient;
	}

	private static int ReadSome(Stream stream, byte[] buffer, CancellationToken cancel)
	{
		using CancellationTokenSource cancellationTokenSource = CancellationTokenSource.CreateLinkedTokenSource(cancel);
		cancellationTokenSource.CancelAfter(IdleLimit);
		try
		{
			return stream.ReadAsync(buffer, cancellationTokenSource.Token).AsTask().GetAwaiter()
				.GetResult();
		}
		catch (OperationCanceledException) when (!cancel.IsCancellationRequested)
		{
			throw new IOException($"The download stopped: no data came for {IdleLimit.TotalSeconds:0} seconds. " + "Check the internet connection and press Update again (it continues where it stopped).");
		}
	}

	internal static long? FreeSpace(string root)
	{
		try
		{
			long availableFreeSpace = new DriveInfo(Path.GetPathRoot(Path.GetFullPath(root))).AvailableFreeSpace;
			return (availableFreeSpace <= 0 && LauncherEnvironment.IsWine) ? ((long?)null) : new long?(availableFreeSpace);
		}
		catch (Exception ex) when ((ex is IOException || ex is UnauthorizedAccessException || ex is ArgumentException) ? true : false)
		{
			return null;
		}
	}

	private static List<ListedFile> DownloadList(HttpClient client, ContentPart part)
	{
		using HttpResponseMessage httpResponseMessage = client.GetAsync(part.ListUrl, HttpCompletionOption.ResponseHeadersRead).GetAwaiter().GetResult();
		httpResponseMessage.EnsureSuccessStatusCode();
		using Stream stream = httpResponseMessage.Content.ReadAsStream();
		using MemoryStream memoryStream = new MemoryStream();
		byte[] buffer = new byte[81920];
		int count;
		while ((count = ReadSome(stream, buffer, CancellationToken.None)) > 0)
		{
			memoryStream.Write(buffer, 0, count);
			if (memoryStream.Length > 8388608)
			{
				throw new InvalidDataException("The file list of " + part.Title + " is larger than expected.");
			}
		}
		byte[] array = memoryStream.ToArray();
		if (!Convert.ToHexString(SHA256.HashData(array)).Equals(part.ListSha256, StringComparison.OrdinalIgnoreCase))
		{
			throw new InvalidDataException("The file list of " + part.Title + " failed its check.");
		}
		JsonArray jsonArray = JsonNode.Parse(array)["files"].AsArray();
		List<ListedFile> list = new List<ListedFile>(jsonArray.Count);
		foreach (JsonNode item in jsonArray)
		{
			string value = item["path"].GetValue<string>();
			CheckPath(value);
			list.Add(new ListedFile(value, item["size"].GetValue<long>(), item["sha256"].GetValue<string>()));
		}
		return list;
	}

	private static void CheckPath(string path)
	{
		string[] array = path.Split('/');
		bool flag = array.Any((string p) =>
		{
			bool flag3 = (((p != null && p.Length == 0) || p == "." || p == "..") ? true : false);
			return flag3 || p.Contains(':') || p.Contains('\\');
		}) || GameInstaller.IsDiscFile(path);
		if (!flag)
		{
			bool flag2;
			switch (array[0].ToLowerInvariant())
			{
			case "savedata":
			case "config":
			case "modloader":
			case "logs":
			case "backups":
				flag2 = true;
				break;
			default:
				flag2 = false;
				break;
			}
			flag = flag2;
		}
		if (flag || (!path.StartsWith("content/", StringComparison.OrdinalIgnoreCase) && !path.StartsWith("CharacterSelect/", StringComparison.OrdinalIgnoreCase) && !path.StartsWith("UltimateCustomize/", StringComparison.OrdinalIgnoreCase)))
		{
			throw new InvalidDataException("A content file has an unsafe path: " + path);
		}
	}

	private static string TargetPath(string root, string path)
	{
		return Path.Combine(root, Path.Combine(path.Split('/')));
	}

	private static long Download(HttpClient client, ContentPart part, string zipPath, CancellationToken cancel, Action<long> report)
	{
		Directory.CreateDirectory(Path.GetDirectoryName(zipPath));
		string text = zipPath + ".part";
		if (File.Exists(zipPath) && new FileInfo(zipPath).Length == part.ZipSize && Sha256File(zipPath).Equals(part.ZipSha256, StringComparison.OrdinalIgnoreCase))
		{
			return 0L;
		}
		TryDelete(zipPath);
		long num = (File.Exists(text) ? new FileInfo(text).Length : 0);
		if (num > part.ZipSize)
		{
			TryDelete(text);
			num = 0L;
		}
		long num2 = 0L;
		using (HttpRequestMessage httpRequestMessage = new HttpRequestMessage(HttpMethod.Get, part.Url))
		{
			if (num > 0)
			{
				httpRequestMessage.Headers.Range = new RangeHeaderValue(num, null);
			}
			using HttpResponseMessage httpResponseMessage = client.Send(httpRequestMessage, HttpCompletionOption.ResponseHeadersRead, cancel);
			httpResponseMessage.EnsureSuccessStatusCode();
			if (num > 0 && httpResponseMessage.StatusCode != HttpStatusCode.PartialContent)
			{
				num = 0L;
			}
			MediaTypeHeaderValue? contentType = httpResponseMessage.Content.Headers.ContentType;
			if (contentType != null && contentType.MediaType?.Contains("html", StringComparison.OrdinalIgnoreCase) == true)
			{
				throw new InvalidDataException("The link of " + part.Title + " opens a page, not the file.");
			}
			using Stream stream = httpResponseMessage.Content.ReadAsStream(cancel);
			using FileStream fileStream = new FileStream(text, (num > 0) ? FileMode.Append : FileMode.Create, FileAccess.Write, FileShare.None, 1048576);
			byte[] buffer = new byte[1048576];
			int num3;
			while ((num3 = ReadSome(stream, buffer, cancel)) > 0)
			{
				cancel.ThrowIfCancellationRequested();
				fileStream.Write(buffer, 0, num3);
				num2 += num3;
				if (num + num2 > Math.Min(part.ZipSize, 2306867200L))
				{
					throw new InvalidDataException("The download of " + part.Title + " is larger than expected.");
				}
				report(num + num2);
			}
		}
		if (new FileInfo(text).Length != part.ZipSize || !Sha256File(text).Equals(part.ZipSha256, StringComparison.OrdinalIgnoreCase))
		{
			TryDelete(text);
			throw new InvalidDataException("The download of " + part.Title + " failed its check. Try again.");
		}
		File.Move(text, zipPath, overwrite: true);
		return num2;
	}

	private static int Extract(string zipPath, string root, List<ListedFile> wanted, CancellationToken cancel)
	{
		Dictionary<string, ListedFile> dictionary = wanted.ToDictionary((ListedFile f) => f.Path, StringComparer.OrdinalIgnoreCase);
		int num = 0;
		using ZipArchive zipArchive = ZipFile.OpenRead(zipPath);
		foreach (ZipArchiveEntry entry in zipArchive.Entries)
		{
			cancel.ThrowIfCancellationRequested();
			string key = entry.FullName.Replace('\\', '/');
			if (!dictionary.TryGetValue(key, out var value))
			{
				continue;
			}
			string text = TargetPath(root, value.Path);
			Directory.CreateDirectory(Path.GetDirectoryName(text));
			string text2 = text + ".part";
			using (IncrementalHash incrementalHash = IncrementalHash.CreateHash(HashAlgorithmName.SHA256))
			{
				using (Stream stream = entry.Open())
				{
					using FileStream fileStream = new FileStream(text2, FileMode.Create, FileAccess.Write, FileShare.None, 1048576);
					byte[] array = new byte[1048576];
					int count;
					while ((count = stream.Read(array)) > 0)
					{
						incrementalHash.AppendData(array, 0, count);
						fileStream.Write(array, 0, count);
					}
				}
				if (!Convert.ToHexString(incrementalHash.GetHashAndReset()).Equals(value.Sha256, StringComparison.OrdinalIgnoreCase))
				{
					TryDelete(text2);
					throw new InvalidDataException(value.Path + " in the downloaded content failed its check.");
				}
			}
			File.Move(text2, text, overwrite: true);
			dictionary.Remove(key);
			num++;
		}
		if (dictionary.Count > 0)
		{
			throw new InvalidDataException($"The downloaded content is missing {dictionary.Count} file(s), for example {dictionary.Keys.First()}.");
		}
		return num;
	}

	private static string Sha256File(string path)
	{
		using FileStream source = new FileStream(path, FileMode.Open, FileAccess.Read, FileShare.Read, 1048576, FileOptions.SequentialScan);
		return Convert.ToHexString(SHA256.HashData(source));
	}

	private static void TryDelete(string path)
	{
		try
		{
			if (File.Exists(path))
			{
				File.Delete(path);
			}
		}
		catch (Exception ex) when ((ex is IOException || ex is UnauthorizedAccessException) ? true : false)
		{
		}
	}

	public static int IdleTest(string url, string seconds, string report)
	{
		IdleLimit = TimeSpan.FromSeconds(double.Parse(seconds, CultureInfo.InvariantCulture));
		DateTime now = DateTime.Now;
		try
		{
			using HttpClient httpClient = NewClient();
			using HttpResponseMessage httpResponseMessage = httpClient.GetAsync(url, HttpCompletionOption.ResponseHeadersRead).GetAwaiter().GetResult();
			httpResponseMessage.EnsureSuccessStatusCode();
			using Stream stream = httpResponseMessage.Content.ReadAsStream();
			byte[] buffer = new byte[65536];
			long num = 0L;
			int num2;
			while ((num2 = ReadSome(stream, buffer, CancellationToken.None)) > 0)
			{
				num += num2;
			}
			File.WriteAllText(report, $"OK {num} bytes in {(DateTime.Now - now).TotalSeconds:F1} s (wine={LauncherEnvironment.IsWine})");
			return 0;
		}
		catch (Exception ex)
		{
			File.WriteAllText(report, $"STOPPED after {(DateTime.Now - now).TotalSeconds:F1} s: {ex.GetType().Name}: {ex.Message}");
			return 1;
		}
	}

	public static int Test(string report)
	{
		List<string> list = new List<string>
		{
			"root: " + Root,
			$"ready before: {IsReady()}"
		};
		try
		{
			ContentInfo contentInfo = UpdateService.FetchAsync().GetAwaiter().GetResult()?.Content;
			if ((object)contentInfo == null)
			{
				list.Add("FAILED: no content in the list (" + (UpdateService.LastCheckError ?? "none") + ")");
				File.WriteAllLines(report, list);
				return 1;
			}
			list.Add($"content {contentInfo.Version}: {contentInfo.Parts.Count} parts, {Outdated(contentInfo).Count} not recorded");
			DateTime now = DateTime.Now;
			Result result = Install(contentInfo, Root, null, CancellationToken.None);
			list.Add($"checked {result.PartsChecked}, downloaded {result.PartsDownloaded} parts ({result.BytesDownloaded / 1048576} MB), wrote {result.FilesWritten} files");
			list.Add($"time: {(DateTime.Now - now).TotalSeconds:F0} s");
			list.Add($"ready after: {IsReady()}");
			File.WriteAllLines(report, list);
			return 0;
		}
		catch (Exception ex)
		{
			list.Add("FAILED: " + ex.GetType().Name + ": " + ex.Message);
			list.Add($"ready after: {IsReady()}");
			File.WriteAllLines(report, list);
			return 1;
		}
	}
}
