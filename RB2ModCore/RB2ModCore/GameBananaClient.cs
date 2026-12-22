using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Net;
using System.Net.Http;
using System.Net.Http.Headers;
using System.Security.Cryptography;
using System.Text.Json.Nodes;
using System.Text.RegularExpressions;
using System.Threading;
using System.Threading.Tasks;

namespace RB2ModCore;

public sealed class GameBananaClient
{
	public const int GameId = 16075;

	public const string GamePage = "https://gamebanana.com/games/16075";

	public static readonly string[] Archives = new string[3] { ".zip", ".7z", ".rar" };

	public static readonly (string Key, string Label)[] Sorts = new (string, string)[5]
	{
		("Generic_NewAndUpdated", "New and updated"),
		("Generic_Newest", "Newest"),
		("Generic_MostDownloaded", "Most downloaded"),
		("Generic_MostLiked", "Most liked"),
		("Generic_MostViewed", "Most viewed")
	};

	private const string Api = "https://gamebanana.com/apiv11";

	private static readonly HttpClient Http = MakeClient();

	private readonly Dictionary<int, IReadOnlyList<string>> contents = new Dictionary<int, IReadOnlyList<string>>();

	private readonly Dictionary<string, byte[]> images = new Dictionary<string, byte[]>(StringComparer.Ordinal);

	private static HttpClient MakeClient()
	{
		return new HttpClient(new SocketsHttpHandler
		{
			AutomaticDecompression = DecompressionMethods.All,
			PooledConnectionLifetime = TimeSpan.FromMinutes(5L)
		})
		{
			Timeout = TimeSpan.FromSeconds(40L),
			DefaultRequestHeaders = 
			{
				UserAgent = 
				{
					new ProductInfoHeaderValue("RB2ModManager", typeof(GameBananaClient).Assembly.GetName().Version?.ToString(3) ?? "1.0")
				}
			}
		};
	}

	private static async Task<JsonNode?> Get(string url, CancellationToken cancel)
	{
		using HttpResponseMessage response = await Http.GetAsync(url, cancel).ConfigureAwait(continueOnCapturedContext: false);
		if (!response.IsSuccessStatusCode)
		{
			throw new HttpRequestException($"GameBanana answered {(int)response.StatusCode} {response.ReasonPhrase}.");
		}
		return JsonNode.Parse(await response.Content.ReadAsStringAsync(cancel).ConfigureAwait(continueOnCapturedContext: false));
	}

	public async Task<GbPage> Browse(int page, string sort, int? category, string? search, CancellationToken cancel = default(CancellationToken))
	{
		string text;
		if (!string.IsNullOrWhiteSpace(search))
		{
			text = $"{"https://gamebanana.com/apiv11"}/Util/Search/Results?_sModelName=Mod&_sOrder=best_match&_idGameRow={16075}&_sSearchString={Uri.EscapeDataString(search.Trim())}&_nPage={page}";
		}
		else
		{
			text = $"{"https://gamebanana.com/apiv11"}/Mod/Index?_nPage={page}&_nPerpage=20&_aFilters%5BGeneric_Game%5D={16075}&_sSort={sort}";
			if (category.HasValue)
			{
				int valueOrDefault = category.GetValueOrDefault();
				text += $"&_aFilters%5BGeneric_Category%5D={valueOrDefault}";
			}
		}
		JsonObject obj = ((await Get(text, cancel).ConfigureAwait(continueOnCapturedContext: false)) as JsonObject) ?? throw new InvalidDataException("GameBanana sent no list.");
		List<GbMod> list = (from m in ((obj["_aRecords"] as JsonArray) ?? new JsonArray()).OfType<JsonObject>().Where((JsonObject r) =>
			{
				string text2 = Text(r["_sModelName"]);
				return (text2 == null || text2 == "Mod") ? true : false;
			}).Select(ParseMod)
			where m.Id > 0
			select m).ToList();
		JsonNode jsonNode = obj["_aMetadata"];
		return new GbPage(list, Int(jsonNode?["_nRecordCount"]) ?? list.Count, jsonNode?["_bIsComplete"]?.GetValue<bool>() ?? true);
	}

	public async Task<List<GbCategory>> Categories(CancellationToken cancel = default(CancellationToken))
	{
		return (from c in (((await Get($"{"https://gamebanana.com/apiv11"}/Mod/Categories?_idGameRow={16075}&_sSort=a_to_z&_bShowEmpty=false", cancel).ConfigureAwait(continueOnCapturedContext: false)) as JsonArray) ?? new JsonArray()).OfType<JsonObject>()
			select new GbCategory(Int(c["_idRow"]).GetValueOrDefault(), Text(c["_sName"]) ?? "", Int(c["_nItemCount"]).GetValueOrDefault()) into c
			where c.Id > 0
			select c).ToList();
	}

	public async Task<GbProfile> Profile(int id, CancellationToken cancel = default(CancellationToken))
	{
		JsonObject jsonObject = ((await Get($"{"https://gamebanana.com/apiv11"}/Mod/{id}/ProfilePage", cancel).ConfigureAwait(continueOnCapturedContext: false)) as JsonObject) ?? throw new InvalidDataException("GameBanana sent no page.");
		return new GbProfile(ParseMod(jsonObject), PlainText(Text(jsonObject["_sText"]) ?? ""), Int(jsonObject["_nDownloadCount"]).GetValueOrDefault(), ParseFiles(jsonObject["_aFiles"]));
	}

	public async Task<Dictionary<int, List<GbFile>>> Files(IEnumerable<int> ids, CancellationToken cancel = default(CancellationToken))
	{
		Dictionary<int, List<GbFile>> result = new Dictionary<int, List<GbFile>>();
		foreach (int[] item in ids.Distinct().Chunk(40))
		{
			foreach (JsonObject item2 in (((await Get("https://gamebanana.com/apiv11/Mod/Multi?_csvRowIds=" + string.Join(',', item) + "&_csvProperties=_idRow,_aFiles", cancel).ConfigureAwait(continueOnCapturedContext: false)) as JsonArray) ?? new JsonArray()).OfType<JsonObject>())
			{
				int? num = Int(item2["_idRow"]);
				if (num.HasValue)
				{
					int valueOrDefault = num.GetValueOrDefault();
					result[valueOrDefault] = ParseFiles(item2["_aFiles"]);
				}
			}
		}
		return result;
	}

	public async Task<IReadOnlyList<string>> ArchiveContents(int fileId, CancellationToken cancel = default(CancellationToken))
	{
		lock (contents)
		{
			if (contents.TryGetValue(fileId, out IReadOnlyList<string> value))
			{
				return value;
			}
		}
		JsonArray obj = (await Get($"https://api.gamebanana.com/Core/Item/Data?itemtype=File&itemid={fileId}&fields=aFlattenedFileList()", cancel).ConfigureAwait(continueOnCapturedContext: false)) as JsonArray;
		List<string> list = ((((obj != null) ? obj.FirstOrDefault() : null) is JsonArray source) ? (from f in source
			select Text(f) ?? "" into f
			where f.Length > 0
			select f).ToList() : new List<string>());
		lock (contents)
		{
			contents[fileId] = list;
		}
		return list;
	}

	public async Task<List<string>> Rb2ModsIn(GbFile file, CancellationToken cancel = default(CancellationToken))
	{
		if (file.IsRb2Mod)
		{
			return new List<string>(1) { file.Name };
		}
		if (!file.IsArchive)
		{
			return new List<string>();
		}
		return (from f in await ArchiveContents(file.Id, cancel).ConfigureAwait(continueOnCapturedContext: false)
			where f.EndsWith(".rb2mod", StringComparison.OrdinalIgnoreCase)
			select f.Replace('\\', '/').Split('/')[^1]).ToList();
	}

	public async Task<string> Download(GbFile file, string folder, IProgress<double>? progress, CancellationToken cancel = default(CancellationToken))
	{
		Directory.CreateDirectory(folder);
		string value = string.Concat(from c in Path.GetFileName(file.Name)
			select (!Enumerable.Contains(Path.GetInvalidFileNameChars(), c)) ? c : '_');
		string target = Path.Combine(folder, $"{file.Id}_{value}");
		string part = target + ".part";
		using (HttpResponseMessage response = await Http.GetAsync(file.DownloadUrl, HttpCompletionOption.ResponseHeadersRead, cancel).ConfigureAwait(continueOnCapturedContext: false))
		{
			if (!response.IsSuccessStatusCode)
			{
				throw new HttpRequestException($"The download failed: GameBanana answered {(int)response.StatusCode}.");
			}
			long total = response.Content.Headers.ContentLength ?? file.Size;
			await using Stream input = await response.Content.ReadAsStreamAsync(cancel).ConfigureAwait(continueOnCapturedContext: false);
			await using FileStream output = File.Create(part);
			byte[] buffer = new byte[65536];
			long done = 0L;
			while (true)
			{
				int num;
				int read = (num = await input.ReadAsync(buffer, cancel).ConfigureAwait(continueOnCapturedContext: false));
				if (num <= 0)
				{
					break;
				}
				await output.WriteAsync(buffer.AsMemory(0, read), cancel).ConfigureAwait(continueOnCapturedContext: false);
				done += read;
				if (total > 0)
				{
					progress?.Report(Math.Min(1.0, (double)done / (double)total));
				}
			}
		}
		if (file.Md5.Length == 32)
		{
			string md5;
			await using (FileStream output = File.OpenRead(part))
			{
				md5 = Convert.ToHexStringLower(await MD5.HashDataAsync(output, cancel).ConfigureAwait(continueOnCapturedContext: false));
			}
			if (!md5.Equals(file.Md5, StringComparison.OrdinalIgnoreCase))
			{
				File.Delete(part);
				throw new InvalidDataException(file.Name + " arrived damaged (its checksum doesn't match GameBanana's). Try again.");
			}
		}
		File.Move(part, target, overwrite: true);
		return target;
	}

	public async Task<byte[]> Image(string url, CancellationToken cancel = default(CancellationToken))
	{
		lock (images)
		{
			if (images.TryGetValue(url, out byte[] value))
			{
				return value;
			}
		}
		byte[] array = await Http.GetByteArrayAsync(url, cancel).ConfigureAwait(continueOnCapturedContext: false);
		lock (images)
		{
			images[url] = array;
		}
		return array;
	}

	private static GbMod ParseMod(JsonObject r)
	{
		List<GbImage> list = new List<GbImage>();
		foreach (JsonObject item in ((r["_aPreviewMedia"]?["_aImages"] as JsonArray) ?? new JsonArray()).OfType<JsonObject>())
		{
			string root = Text(item["_sBaseUrl"]);
			string file = Text(item["_sFile"]);
			if (root != null && file != null)
			{
				list.Add(new GbImage(Url(Text(item["_sFile220"]) ?? Text(item["_sFile100"])), Url(Text(item["_sFile530"]) ?? Text(item["_sFile220"])), Url(file)));
			}
			string Url(string? sized)
			{
				return root + "/" + (sized ?? file);
			}
		}
		string category = Text(r["_aRootCategory"]?["_sName"]) ?? Text(r["_aCategory"]?["_sName"]) ?? "";
		return new GbMod(Int(r["_idRow"]).GetValueOrDefault(), WebUtility.HtmlDecode(Text(r["_sName"]) ?? ""), Text(r["_sProfileUrl"]) ?? "", Text(r["_aSubmitter"]?["_sName"]) ?? "", category, Text(r["_sVersion"]) ?? "", Time(r["_tsDateAdded"]), Time(r["_tsDateModified"] ?? r["_tsDateAdded"]), Int(r["_nLikeCount"]).GetValueOrDefault(), Int(r["_nViewCount"]).GetValueOrDefault(), list, r["_bIsObsolete"]?.GetValue<bool>() ?? false);
	}

	private static List<GbFile> ParseFiles(JsonNode? node)
	{
		return (from f in ((node as JsonArray) ?? new JsonArray()).OfType<JsonObject>().Select((JsonObject f) =>
			{
				int valueOrDefault = Int(f["_idRow"]).GetValueOrDefault();
				string name = Text(f["_sFile"]) ?? "";
				long size = Long(f["_nFilesize"]);
				string downloadUrl = Text(f["_sDownloadUrl"]) ?? "";
				string md = Text(f["_sMd5Checksum"]) ?? "";
				DateTimeOffset added = Time(f["_tsDateAdded"]);
				string version = Text(f["_sVersion"]) ?? "";
				string description = WebUtility.HtmlDecode(Text(f["_sDescription"]) ?? "");
				string text = Text(f["_sAvResult"]);
				bool clean = ((text == null || text == "clean") ? true : false);
				return new GbFile(valueOrDefault, name, size, downloadUrl, md, added, version, description, clean, Int(f["_nDownloadCount"]).GetValueOrDefault());
			})
			where f.Id > 0 && f.DownloadUrl.Length > 0
			select f).ToList();
	}

	public static string PlainText(string html)
	{
		return Regex.Replace(Regex.Replace(WebUtility.HtmlDecode(Regex.Replace(Regex.Replace(Regex.Replace(html, "<\\s*(br|/p|/h\\d|/li|/div)\\s*/?>", "\n", RegexOptions.IgnoreCase), "<\\s*li[^>]*>", "• ", RegexOptions.IgnoreCase), "<[^>]+>", "")), "[ \\t]+", " "), "\\n\\s*\\n\\s*\\n+", "\n\n").Trim();
	}

	private static DateTimeOffset Time(JsonNode? node)
	{
		long num = Long(node);
		if (num <= 0)
		{
			return DateTimeOffset.MinValue;
		}
		return DateTimeOffset.FromUnixTimeSeconds(num);
	}

	private static string? Text(JsonNode? node)
	{
		if (!(node is JsonValue jsonValue) || !jsonValue.TryGetValue<string>(out string value))
		{
			return null;
		}
		return value;
	}

	private static int? Int(JsonNode? node)
	{
		if (!(node is JsonValue jsonValue) || !jsonValue.TryGetValue<long>(out var value))
		{
			return v2(node);
		}
		return (int)value;
	}

	private static int? v2(JsonNode? node)
	{
		if (!(node is JsonValue jsonValue) || !jsonValue.TryGetValue<string>(out string value) || !int.TryParse(value, CultureInfo.InvariantCulture, out var result))
		{
			return null;
		}
		return result;
	}

	private static long Long(JsonNode? node)
	{
		if (!(node is JsonValue jsonValue) || !jsonValue.TryGetValue<long>(out var value))
		{
			return 0L;
		}
		return value;
	}
}
