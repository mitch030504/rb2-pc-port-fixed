using System;
using System.Buffers.Binary;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.IO.Compression;
using System.Linq;
using System.Text;
using System.Text.Json;
using System.Text.Json.Nodes;
using System.Text.RegularExpressions;

namespace RB2ModCore;

public static class Rb2ModFile
{
	public const string Extension = ".rb2mod";

	public const string ManifestName = "rb2mod.json";

	public const long MaxTotalBytes = 8589934592L;

	public static readonly string[] Stored = new string[7] { ".zpak", ".pak", ".png", ".jpg", ".dds", ".xma", ".wav" };

	public static readonly string[] Refused = new string[12]
	{
		".exe", ".dll", ".bat", ".cmd", ".ps1", ".vbs", ".js", ".msi", ".com", ".scr",
		".lnk", ".reg"
	};

	internal static readonly JsonDocumentOptions Lenient = new JsonDocumentOptions
	{
		CommentHandling = JsonCommentHandling.Skip,
		AllowTrailingCommas = true
	};

	private static readonly byte[] SealMagic = new byte[8] { 82, 66, 50, 77, 83, 69, 65, 76 };

	public static bool IsSealed(string path)
	{
		try
		{
			using FileStream fileStream = File.OpenRead(path);
			Span<byte> span = stackalloc byte[8];
			return fileStream.Read(span) == 8 && span.SequenceEqual(SealMagic);
		}
		catch
		{
			return false;
		}
	}

	public static ModInfo Read(string path)
	{
		if (IsSealed(path))
		{
			return ReadSealed(path);
		}
		using ZipArchive zipArchive = ZipFile.OpenRead(path);
		Check(zipArchive);
		JsonObject jsonObject = ReadJson(zipArchive.GetEntry("rb2mod.json") ?? throw new InvalidDataException("Not a .rb2mod: rb2mod.json is missing.")) ?? throw new InvalidDataException("rb2mod.json is not an object.");
		if (jsonObject["format"]?.GetValue<string>() != "rb2mod")
		{
			throw new InvalidDataException("rb2mod.json: format is not \"rb2mod\".");
		}
		if (Int(jsonObject["format_version"]).GetValueOrDefault() > 1)
		{
			throw new InvalidDataException("This mod needs a newer Mod Manager.");
		}
		List<PackageInfo> list = new List<PackageInfo>();
		foreach (JsonObject item in ((jsonObject["packages"] as JsonArray) ?? new JsonArray()).OfType<JsonObject>())
		{
			string text = Text(item["kind"]) ?? "character";
			string text2 = Text(item["folder"]) ?? "";
			if (text != "character")
			{
				list.Add(new PackageInfo(text, text2, Int(item["id"]) ?? (-1), Text(item["name"]) ?? text2, RetailEdit: false, Array.Empty<FormInfo>()));
				continue;
			}
			if (!Regex.IsMatch(text2, "^\\d{3}_[A-Za-z0-9_\\-]+$"))
			{
				throw new InvalidDataException("Invalid package folder \"" + text2 + "\".");
			}
			JsonObject jsonObject2 = ReadJson(zipArchive.GetEntry("Characters/" + text2 + "/character.json") ?? throw new InvalidDataException(text2 + ": character.json is missing.")) ?? throw new InvalidDataException(text2 + ": character.json is not an object.");
			int id = Int(item["id"]) ?? Int(jsonObject2["id"]) ?? int.Parse(text2.Substring(0, 3), CultureInfo.InvariantCulture);
			list.Add(new PackageInfo(text, text2, id, Text(item["name"]) ?? Text(jsonObject2["name"]) ?? text2, item["retail_edit"]?.GetValue<bool>() ?? false, Forms(jsonObject2, id)));
		}
		if (list.Count == 0)
		{
			foreach (string item2 in (from e in zipArchive.Entries
				select e.FullName.Replace('\\', '/').Split('/')[0] into t
				where (t == "Maps" || t == "Overrides") ? true : false
				select t).Distinct())
			{
				list.Add(new PackageInfo((item2 == "Maps") ? "maps" : "override", item2, -1, item2, RetailEdit: false, Array.Empty<FormInfo>()));
			}
		}
		if (list.Count == 0)
		{
			throw new InvalidDataException("The mod has nothing the game loads.");
		}
		byte[] preview = null;
		string text3 = Text(jsonObject["preview"]);
		if (text3 != null)
		{
			ZipArchiveEntry entry = zipArchive.GetEntry(text3);
			if (entry != null && entry.Length < 16777216)
			{
				using Stream stream = entry.Open();
				using MemoryStream memoryStream = new MemoryStream();
				stream.CopyTo(memoryStream);
				preview = memoryStream.ToArray();
			}
		}
		return new ModInfo(path, Text(jsonObject["name"]) ?? Path.GetFileNameWithoutExtension(path), Text(jsonObject["author"]) ?? "", Text(jsonObject["version"]) ?? "", Text(jsonObject["description"]) ?? "", Text(jsonObject["created"]) ?? "", list, preview);
	}

	private static ModInfo ReadSealed(string path)
	{
		byte[] array = File.ReadAllBytes(path);
		if (array.Length < 9 || !array.AsSpan(0, 8).SequenceEqual(SealMagic))
		{
			throw new InvalidDataException("Not a sealed .rb2mod.");
		}
		int p = 9;
		byte[] bytes = ReadHeaderBlob(array, ref p);
		byte[] array2 = ReadHeaderBlob(array, ref p);
		string json = Encoding.UTF8.GetString(bytes);
		JsonDocumentOptions lenient = Lenient;
		JsonObject jsonObject = (JsonNode.Parse(json, null, lenient) as JsonObject) ?? throw new InvalidDataException("rb2mod.json is not an object.");
		if (jsonObject["format"]?.GetValue<string>() != "rb2mod")
		{
			throw new InvalidDataException("rb2mod.json: format is not \"rb2mod\".");
		}
		if (Int(jsonObject["format_version"]).GetValueOrDefault() > 1)
		{
			throw new InvalidDataException("This mod needs a newer Mod Manager.");
		}
		List<PackageInfo> list = new List<PackageInfo>();
		foreach (JsonObject item in ((jsonObject["packages"] as JsonArray) ?? new JsonArray()).OfType<JsonObject>())
		{
			string text = Text(item["kind"]) ?? "character";
			string text2 = Text(item["folder"]) ?? "";
			int num = Int(item["id"]) ?? ((text2.Length >= 3 && int.TryParse(text2.Substring(0, 3), out var result)) ? result : (-1));
			string text3 = Text(item["name"]) ?? text2;
			List<FormInfo> list2 = new List<FormInfo>();
			if (text == "character")
			{
				for (int i = 0; i < Math.Max(1, Int(item["forms"]) ?? 1); i++)
				{
					list2.Add(new FormInfo(num + i, (i == 0) ? text3 : "", -1, Array.Empty<int>()));
				}
			}
			list.Add(new PackageInfo(text, text2, num, text3, item["retail_edit"]?.GetValue<bool>() ?? false, list2));
		}
		if (list.Count == 0)
		{
			throw new InvalidDataException("The mod has nothing the game loads.");
		}
		return new ModInfo(path, Text(jsonObject["name"]) ?? Path.GetFileNameWithoutExtension(path), Text(jsonObject["author"]) ?? "", Text(jsonObject["version"]) ?? "", Text(jsonObject["description"]) ?? "", Text(jsonObject["created"]) ?? "", list, (array2.Length != 0) ? array2 : null);
	}

	private static byte[] ReadHeaderBlob(byte[] d, ref int p)
	{
		if (p + 4 > d.Length)
		{
			throw new InvalidDataException("Sealed .rb2mod is truncated.");
		}
		uint num = BinaryPrimitives.ReadUInt32LittleEndian(d.AsSpan(p, 4));
		p += 4;
		if (p + num > d.Length)
		{
			throw new InvalidDataException("Sealed .rb2mod is truncated.");
		}
		byte[] result = d.AsSpan(p, (int)num).ToArray();
		p += (int)num;
		return result;
	}

	internal static void Check(ZipArchive zip)
	{
		long num = 0L;
		foreach (ZipArchiveEntry entry in zip.Entries)
		{
			string text = entry.FullName.Replace('\\', '/');
			if (text.StartsWith('/') || text.Contains(':') || text.Split('/').Any((string part) => part == ".."))
			{
				throw new InvalidDataException("Unsafe path in the mod: " + entry.FullName);
			}
			if (Enumerable.Contains(Refused, Path.GetExtension(text).ToLowerInvariant()))
			{
				throw new InvalidDataException("The mod contains a program (" + entry.FullName + "); it is not installed.");
			}
			num += entry.Length;
			if (num > 8589934592L)
			{
				throw new InvalidDataException("The mod is larger than 8 GB once extracted.");
			}
		}
	}

	public static IReadOnlyList<FormInfo> Forms(JsonObject json, int id)
	{
		List<FormInfo> list = new List<FormInfo>();
		foreach (JsonObject item in ((json["forms"] as JsonArray) ?? new JsonArray()).OfType<JsonObject>())
		{
			List<int> destinations = (from b in ((item["transformer"]?["branches"] as JsonArray) ?? new JsonArray()).OfType<JsonObject>()
				select Int(b["destination_id"])).OfType<int>().ToList();
			list.Add(new FormInfo(Int(item["id"]) ?? id, Text(item["name"]) ?? "", Int(item["presentation_id"]) ?? (-1), destinations));
		}
		if (list.Count == 0)
		{
			list.Add(new FormInfo(id, Text(json["name"]) ?? "", -1, Array.Empty<int>()));
		}
		return list;
	}

	internal static JsonObject? ReadJson(ZipArchiveEntry entry)
	{
		using StreamReader streamReader = new StreamReader(entry.Open());
		string json = streamReader.ReadToEnd();
		JsonDocumentOptions lenient = Lenient;
		return JsonNode.Parse(json, null, lenient) as JsonObject;
	}

	internal static string? Text(JsonNode? node)
	{
		if (!(node is JsonValue jsonValue) || !jsonValue.TryGetValue<string>(out string value))
		{
			return null;
		}
		return value;
	}

	internal static int? Int(JsonNode? node)
	{
		if (!(node is JsonValue jsonValue))
		{
			return null;
		}
		if (!jsonValue.TryGetValue<int>(out var value))
		{
			if (!jsonValue.TryGetValue<double>(out var value2))
			{
				if (!jsonValue.TryGetValue<string>(out string value3) || !int.TryParse(value3, out var result))
				{
					return null;
				}
				return result;
			}
			return (int)value2;
		}
		return value;
	}
}
