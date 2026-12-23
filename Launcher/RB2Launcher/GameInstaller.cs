using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Security.Cryptography;
using System.Text;
using System.Threading;
using System.Threading.Tasks;
using Microsoft.Win32.SafeHandles;

namespace RB2Launcher;

public static class GameInstaller
{
	private sealed record DiscFile(string Path, long Size, string Sha256);

	public sealed record Progress(string Stage, double Share);

	private sealed record SourceFile(SafeFileHandle Handle, long Offset, long Size);

	private sealed class Source : IDisposable
	{
		private readonly List<SafeFileHandle> handles = new List<SafeFileHandle>();

		public readonly Dictionary<string, SourceFile> Files = new Dictionary<string, SourceFile>(StringComparer.OrdinalIgnoreCase);

		public string Kind = "";

		public SafeFileHandle Open(string path)
		{
			SafeFileHandle safeFileHandle = File.OpenHandle(path, FileMode.Open, FileAccess.Read, FileShare.Read, FileOptions.SequentialScan, 0L);
			handles.Add(safeFileHandle);
			return safeFileHandle;
		}

		public void Dispose()
		{
			foreach (SafeFileHandle handle in handles)
			{
				handle.Dispose();
			}
		}
	}

	private sealed record LooseEntry(int Index, string RelativePath, long Size);

	private sealed class SyncProgress(Action<Progress> report) : IProgress<Progress>
	{
		public void Report(Progress value)
		{
			report(value);
		}
	}

	public static string RequiredGame => LauncherEnvironment.IsNative ? "Dragon Ball: Raging Blast 2 (USA, first release) for Xbox 360" : "Dragon Ball: Raging Blast 2 (USA) (Rev 1) for Xbox 360";

	private const string FirstRelease = "A7008A47C69D5620";  // the start of the SHA-256 of default.xex

	private const int Sector = 2048;

	private static readonly byte[] XdvdfsMagic = Encoding.ASCII.GetBytes("MICROSOFT*XBOX*MEDIA");

	private static readonly long[] PartitionOffsets = new long[4] { 0L, 265879552L, 34078720L, 405798912L };

	private static readonly DiscFile[] Disc = new DiscFile[21]
	{
		new DiscFile("default.xex", 7151616L, "D0291E647C33A583"),
		new DiscFile("nxeart", 1019904L, "50D8F3A24C171074"),
		new DiscFile("data/X360/st_pack_x360.dir", 188L, "36DD8E70A283E69F"),
		new DiscFile("data/X360/movie/animation_movie_00.wmv", 175607365L, "69B9AEAA8BD3D936"),
		new DiscFile("data/X360/movie/animation_movie_01.wmv", 246327941L, "A5D1DDE2106AFE0F"),
		new DiscFile("data/X360/movie/animation_movie_02.wmv", 278872295L, "E1CE02F644C0C640"),
		new DiscFile("data/X360/movie/animation_movie_03.wmv", 246424103L, "D073CF59D8E2F8E1"),
		new DiscFile("data/X360/movie/animation_movie_04.wmv", 86806345L, "9A693C9C8D759EB4"),
		new DiscFile("data/X360/movie/c_Pin001-003.wmv", 14261199L, "6BD08FF987098ED1"),
		new DiscFile("data/X360/movie/c_Pout001.wmv", 16925223L, "A3EF8E984D53A619"),
		new DiscFile("data/X360/movie/c_Sin001-003.wmv", 15749193L, "367B2FA0D41785A4"),
		new DiscFile("data/X360/movie/c_Sout001.wmv", 18093223L, "CCE64B18BAC87B1D"),
		new DiscFile("data/X360/movie/opening_US_movie.wmv", 57485709L, "48B9DF45D8295E8D"),
		new DiscFile("data/X360/movie/staffroll_US_movie.wmv", 280502495L, "EFBFD8106C7EA08A"),
		new DiscFile("data/X360/movie/staffroll_bad_US_movie.wmv", 278382495L, "50D14B7298A86D7B"),
		new DiscFile("data/X360/st_pack_battle_character_pt_x360.afs", 1231267840L, "98F44920D11C26E9"),
		new DiscFile("data/X360/st_pack_battle_map_pt_x360.afs", 565481472L, "858EE2873AD11D94"),
		new DiscFile("data/X360/st_pack_battle_others_pt_x360.afs", 32915456L, "C636E2EC958CBD5E"),
		new DiscFile("data/X360/st_pack_boot_pt_x360.afs", 14630912L, "B2CEF9EACB14FDD3"),
		new DiscFile("data/X360/st_pack_progress_pt_x360.afs", 952963072L, "AF7557B87901D46D"),
		new DiscFile("data/X360/st_pack_sound_pt_x360.afs", 1168394240L, "39AB69439B064004")
	};

	private static readonly (string Stem, string Folder)[] Packs = new (string, string)[6]
	{
		("st_pack_boot_pt_x360", "boot"),
		("st_pack_progress_pt_x360", "progress"),
		("st_pack_battle_character_pt_x360", "characters"),
		("st_pack_battle_map_pt_x360", "maps"),
		("st_pack_battle_others_pt_x360", "battle_others"),
		("st_pack_sound_pt_x360", "sound")
	};

	public static bool IsDiscFile(string relative)
	{
		string path = relative.Replace('\\', '/').TrimStart('/');
		if (path.Equals("assets/default.xex", StringComparison.OrdinalIgnoreCase) || path.Equals("assets/nxeart", StringComparison.OrdinalIgnoreCase) || path.StartsWith("assets/data/", StringComparison.OrdinalIgnoreCase))
		{
			return true;
		}
		return Packs.Any(((string Stem, string Folder) p) => path.StartsWith("content/" + p.Folder + "/", StringComparison.OrdinalIgnoreCase));
	}

	public static bool IsInstalled(string? root = null)
	{
		root ??= LauncherEnvironment.InstallRoot;
		return RB2ModCore.NativeGame.Program(root) != null ? RB2ModCore.NativeGame.Source(root) != null && RB2ModCore.NativeGame.HasCode(root) : File.Exists(Path.Combine(root, "assets", "default.xex"));
	}

	private static Source OpenSource(string path)
	{
		Source source = new Source();
		try
		{
			if (Directory.Exists(path))
			{
				OpenFolder(source, path);
			}
			else
			{
				if (!File.Exists(path))
				{
					throw new FileNotFoundException("Not found: " + path);
				}
				OpenImage(source, path);
			}
			return source;
		}
		catch
		{
			source.Dispose();
			throw;
		}
	}

	private static void OpenFolder(Source source, string folder)
	{
		string text;
		if (!File.Exists(Path.Combine(folder, "default.xex")))
		{
			if (!File.Exists(Path.Combine(folder, "assets", "default.xex")))
			{
				throw new InvalidDataException("This folder has no default.xex. Choose the folder with the game's files (default.xex beside the data folder), or the disc image (.iso).");
			}
			text = Path.Combine(folder, "assets");
		}
		else
		{
			text = folder;
		}
		string path = text;
		source.Kind = "folder";
		DiscFile[] disc = Disc;
		foreach (DiscFile discFile in disc)
		{
			string text2 = Path.Combine(path, Path.Combine(discFile.Path.Split('/')));
			if (File.Exists(text2))
			{
				source.Files[discFile.Path] = new SourceFile(source.Open(text2), 0L, new FileInfo(text2).Length);
			}
		}
	}

	private static void OpenImage(Source source, string image)
	{
		SafeFileHandle handle = source.Open(image);
		long length = RandomAccess.GetLength(handle);
		byte[] array = new byte[XdvdfsMagic.Length + 8];
		long[] partitionOffsets = PartitionOffsets;
		foreach (long num in partitionOffsets)
		{
			long num2 = num + 65536;
			if (num2 + array.Length <= length)
			{
				RandomAccess.Read(handle, array, num2);
				if (array.AsSpan(0, XdvdfsMagic.Length).SequenceEqual(XdvdfsMagic))
				{
					uint sector = BitConverter.ToUInt32(array, XdvdfsMagic.Length);
					uint size = BitConverter.ToUInt32(array, XdvdfsMagic.Length + 4);
					source.Kind = ((num == 0L) ? "disc image (XISO)" : $"disc image (partition at 0x{num:X})");
					ReadDirectory(source, handle, num, sector, size, "", length, 0);
					return;
				}
			}
		}
		throw new InvalidDataException("This file is not an Xbox 360 disc image. Choose the .iso of " + RequiredGame + ".");
	}

	private static void ReadDirectory(Source source, SafeFileHandle handle, long partition, uint sector, uint size, string prefix, long imageLength, int depth)
	{
		if (size == 0 || depth > 32)
		{
			return;
		}
		long num = partition + (long)sector * 2048L;
		if (size > 16777216 || num + size > imageLength)
		{
			throw new InvalidDataException("The disc image is damaged (a folder points outside it).");
		}
		byte[] array = new byte[size];
		RandomAccess.Read(handle, array, num);
		Stack<int> stack = new Stack<int>();
		HashSet<int> hashSet = new HashSet<int>();
		stack.Push(0);
		while (stack.Count > 0)
		{
			int num2 = stack.Pop();
			if (!hashSet.Add(num2) || num2 + 14 > array.Length)
			{
				continue;
			}
			ushort num3 = BitConverter.ToUInt16(array, num2);
			ushort num4 = BitConverter.ToUInt16(array, num2 + 2);
			if (num3 == ushort.MaxValue && num4 == ushort.MaxValue)
			{
				continue;
			}
			uint num5 = BitConverter.ToUInt32(array, num2 + 4);
			uint num6 = BitConverter.ToUInt32(array, num2 + 8);
			byte b = array[num2 + 12];
			byte b2 = array[num2 + 13];
			if (num2 + 14 + b2 > array.Length)
			{
				continue;
			}
			string text = Encoding.Latin1.GetString(array, num2 + 14, b2);
			if (num3 != 0 && num3 != ushort.MaxValue)
			{
				stack.Push(num3 * 4);
			}
			if (num4 != 0 && num4 != ushort.MaxValue)
			{
				stack.Push(num4 * 4);
			}
			string text2 = prefix + text;
			if ((b & 0x10) != 0)
			{
				ReadDirectory(source, handle, partition, num5, num6, text2 + "/", imageLength, depth + 1);
				continue;
			}
			long num7 = partition + (long)num5 * 2048L;
			if (num7 + num6 <= imageLength)
			{
				source.Files[text2] = new SourceFile(handle, num7, num6);
			}
		}
	}

	private static List<LooseEntry> ReadLoose(string root, string stem)
	{
		string path = Path.Combine(root, "content", "manifests", stem + ".loose.tsv");
		if (!File.Exists(path))
		{
			throw new InvalidDataException("The port's file list " + stem + ".loose.tsv is missing from content\\manifests: reinstall the port's package.");
		}
		List<LooseEntry> list = new List<LooseEntry>();
		foreach (string item in File.ReadLines(path).Skip(1))
		{
			string[] array = item.Split('\t');
			if (array.Length >= 3)
			{
				string text = array[1].Replace('\\', '/');
				if (text.Split('/').Any((string p) => (((p != null && p.Length == 0) || p == "." || p == "..") ? true : false) || p.Contains(':')))
				{
					throw new InvalidDataException("Unsafe path in " + stem + ".loose.tsv: " + array[1]);
				}
				list.Add(new LooseEntry(int.Parse(array[0]), text, long.Parse(array[2])));
			}
		}
		return list;
	}

	/// <summary>Takes the pictures for the launcher and the mod manager from the player's disc, if that was not done yet.</summary>
	public static void SaveArtwork(string root)
	{
		if (RB2ModCore.NativeGame.Source(root) is not string path || RB2ModCore.NativeGame.Picture(root, "logo.bgra") != null) return;
		try
		{
			using Source source = OpenSource(path);
			SaveArtwork(source, root);
		}
		catch (Exception error) when (error is IOException or InvalidDataException or UnauthorizedAccessException)
		{
			UpdateService.LogUpdateError("pictures from the disc", "artwork", error);
		}
	}

	private static void SaveArtwork(Source source, string root)
	{
		try
		{
			string folder = Path.Combine(root, "artwork");
			Directory.CreateDirectory(folder);
			SourceFile package = source.Files["nxeart"], boot = source.Files["data/X360/st_pack_boot_pt_x360.afs"];
			(byte[] background, byte[] icon) = DiscArt.Dashboard(Read(package, 0, package.Size));
			byte[] place = Read(boot, 8 + 37 * 8, 8);
			byte[] logo = DiscArt.Logo(Read(boot, BitConverter.ToUInt32(place, 0), BitConverter.ToUInt32(place, 4)));
			File.WriteAllBytes(Path.Combine(folder, "background.jpg"), background);
			File.WriteAllBytes(Path.Combine(folder, "icon.png"), icon);
			File.WriteAllBytes(Path.Combine(folder, "logo.bgra"), logo);  // the last one: SaveArtwork looks for it
		}
		catch (Exception error)  // a damaged file can fail in any way, and the game runs without the pictures
		{
			UpdateService.LogUpdateError("pictures from the disc", "artwork", error);
		}
	}

	private static byte[] Read(SourceFile file, long offset, long size)
	{
		if (offset + size > file.Size) throw new EndOfStreamException("The disc image ends early.");
		byte[] data = new byte[size];
		if (RandomAccess.Read(file.Handle, data, file.Offset + offset) != data.Length) throw new EndOfStreamException("The disc image ends early.");
		return data;
	}

	private static string Sha256Prefix(SourceFile file)
	{
		using IncrementalHash incrementalHash = IncrementalHash.CreateHash(HashAlgorithmName.SHA256);
		byte[] array = new byte[1048576];
		int num2;
		for (long num = 0L; num < file.Size; num += num2)
		{
			num2 = RandomAccess.Read(file.Handle, array.AsSpan(0, (int)Math.Min(array.Length, file.Size - num)), file.Offset + num);
			if (num2 <= 0)
			{
				throw new EndOfStreamException("The disc image ends early.");
			}
			incrementalHash.AppendData(array, 0, num2);
		}
		return Convert.ToHexString(incrementalHash.GetHashAndReset()).Substring(0, 16);
	}

	public static async Task<string> InstallAsync(string sourcePath, string root, IProgress<Progress>? progress = null, CancellationToken cancel = default(CancellationToken))
	{
		return await Task.Run(() => Install(sourcePath, root, progress, cancel), cancel);
	}

	private static string Install(string sourcePath, string root, IProgress<Progress>? progress, CancellationToken cancel)
	{
		long total;
		long done;
		using (Source source = OpenSource(sourcePath))
		{
			progress?.Report(new Progress("Checking the game files…", 0.0));
			if (!source.Files.TryGetValue("default.xex", out SourceFile xex))
			{
				throw new InvalidDataException("No default.xex in it: this is not an Xbox 360 game. The port needs " + RequiredGame + ".");
			}
			DiscFile discFile = Disc[0];
			if (RB2ModCore.NativeGame.Program(root) != null)
			{
				// The new program reads the disc image or folder where it is, so there is nothing to unpack.
				if (Sha256Prefix(xex) != FirstRelease)
				{
					throw new InvalidDataException("This is another version of the game (another region or revision). The program needs " + RequiredGame + ", the version it is made from.");
				}
				if (!RB2ModCore.NativeGame.HasCode(root))
				{
					byte[] code = new byte[xex.Size];
					if (RandomAccess.Read(xex.Handle, code, xex.Offset) != code.Length)
					{
						throw new EndOfStreamException("The disc image ends early.");
					}
					GameCodeBuilder.Build(root, code, (stage, share) => progress?.Report(new Progress(stage, share)), cancel);
				}
				string game = Directory.Exists(sourcePath) && !File.Exists(Path.Combine(sourcePath, "default.xex")) ? Path.Combine(sourcePath, "assets") : sourcePath;
				RB2ModCore.NativeGame.Save(root, [new("title.game_root", Path.GetFullPath(game))]);
				SaveArtwork(source, root);
				return "uses the " + source.Kind + " where it is";
			}
			if (xex.Size != discFile.Size || Sha256Prefix(xex) != discFile.Sha256)
			{
				throw new InvalidDataException("This is another version of the game (another region or revision). The port needs " + RequiredGame + ", the version its program is made from.");
			}
			DiscFile[] disc = Disc;
			foreach (DiscFile discFile2 in disc)
			{
				if (!source.Files.TryGetValue(discFile2.Path, out SourceFile value))
				{
					throw new InvalidDataException("The game files are incomplete: " + discFile2.Path + " is missing.");
				}
				if (value.Size != discFile2.Size)
				{
					throw new InvalidDataException("The game files are damaged: " + discFile2.Path + " has the wrong size.");
				}
			}
			List<(string, string, SourceFile, List<LooseEntry>, (long, long)[])> list = new List<(string, string, SourceFile, List<LooseEntry>, (long, long)[])>();
			(string, string)[] packs = Packs;
			for (int i = 0; i < packs.Length; i++)
			{
				(string, string) tuple = packs[i];
				string item = tuple.Item1;
				string item2 = tuple.Item2;
				SourceFile file = source.Files["data/X360/" + item + ".afs"];
				byte[] array = new byte[8];
				RandomAccess.Read(file.Handle, array, file.Offset);
				if (array[0] != 65 || array[1] != 70 || array[2] != 83 || array[3] != 0)
				{
					throw new InvalidDataException("The game files are damaged: " + item + ".afs is not an archive.");
				}
				int count = BitConverter.ToInt32(array, 4);
				byte[] raw = new byte[count * 8];
				RandomAccess.Read(file.Handle, raw, file.Offset + 8);
				(long, long)[] table = (from num3 in Enumerable.Range(0, count)
					select ((long, long))(BitConverter.ToUInt32(raw, num3 * 8), BitConverter.ToUInt32(raw, num3 * 8 + 4))).ToArray();
				List<LooseEntry> list2 = ReadLoose(root, item);
				if (list2.Count != count || list2.Any((LooseEntry e) => e.Index < 0 || e.Index >= count || table[e.Index].Item2 != e.Size || table[e.Index].Item1 + e.Size > file.Size))
				{
					throw new InvalidDataException("The game files do not match the port's list for " + item + ": the disc image is damaged or another version.");
				}
				list.Add((item, item2, file, list2, table));
			}
			long num = 0L;
			foreach (DiscFile item3 in Disc.Where((DiscFile f) => !f.Path.EndsWith(".afs", StringComparison.Ordinal)))
			{
				if (!File.Exists(AssetPath(root, item3.Path)))
				{
					num += item3.Size;
				}
			}
			foreach (var item4 in list)
			{
				foreach (LooseEntry item5 in item4.Item4)
				{
					if (!File.Exists(ContentPath(root, item4.Item2, item5.RelativePath)))
					{
						num += item5.Size;
					}
				}
			}
			long? num2 = ContentService.FreeSpace(root);
			if (num2.HasValue)
			{
				long valueOrDefault = num2.GetValueOrDefault();
				if (valueOrDefault < num + 268435456)
				{
					throw new IOException($"Not enough free disk space: the game files need {num / 1073741824 + 1} GB, {valueOrDefault / 1073741824} GB are free.", -2147024784);
				}
			}
			total = Disc.Sum((DiscFile f) => f.Size);
			done = 0L;
			byte[] buffer = new byte[4194304];
			foreach (DiscFile file2 in from f in Disc.Skip(1)
				where !f.Path.EndsWith(".afs", StringComparison.Ordinal)
				select f)
			{
				cancel.ThrowIfCancellationRequested();
				string text = AssetPath(root, file2.Path);
				if (File.Exists(text) && new FileInfo(text).Length == file2.Size)
				{
					done += file2.Size;
					continue;
				}
				Report("Copying " + Path.GetFileName(file2.Path) + "…");
				IncrementalHash hash = IncrementalHash.CreateHash(HashAlgorithmName.SHA256);
				try
				{
					SourceFile src = source.Files[file2.Path];
					WriteAtomic(text, (FileStream output) =>
					{
						long num3 = 0L;
						while (num3 < file2.Size)
						{
							cancel.ThrowIfCancellationRequested();
							int num4 = RandomAccess.Read(src.Handle, buffer.AsSpan(0, (int)Math.Min(buffer.Length, file2.Size - num3)), src.Offset + num3);
							if (num4 <= 0)
							{
								throw new EndOfStreamException("The disc image ends early.");
							}
							hash.AppendData(buffer, 0, num4);
							output.Write(buffer, 0, num4);
							num3 += num4;
							done += num4;
							if (num3 % 67108864 < num4)
							{
								Report("Copying " + Path.GetFileName(file2.Path) + "…");
							}
						}
						if (Convert.ToHexString(hash.GetHashAndReset()).Substring(0, 16) != file2.Sha256)
						{
							throw new InvalidDataException("The disc image is damaged: " + file2.Path + " failed its check.");
						}
					});
				}
				finally
				{
					if (hash != null)
					{
						((IDisposable)hash).Dispose();
					}
				}
			}
			foreach (var item6 in list)
			{
				(string Stem, string Folder, SourceFile File, List<LooseEntry> Entries, (long Offset, long Size)[] Table) plan = item6;
				DiscFile discFile3 = Disc.First((DiscFile f) => f.Path == "data/X360/" + plan.Stem + ".afs");
				List<LooseEntry> list3 = plan.Entries.OrderBy((LooseEntry e) => plan.Table[e.Index].Offset).ToList();
				List<string> list4 = new List<string>();
				IncrementalHash hash2 = IncrementalHash.CreateHash(HashAlgorithmName.SHA256);
				long position;
				try
				{
					position = 0L;
					string stage = "Unpacking " + plan.Folder + "…";
					try
					{
						long tickCount = Environment.TickCount64;
						foreach (LooseEntry item7 in list3)
						{
							cancel.ThrowIfCancellationRequested();
							var (offset, size) = plan.Table[item7.Index];
							if (offset < position)
							{
								throw new InvalidDataException(plan.Stem + ".afs has overlapping entries.");
							}
							HashRange(offset);
							string text2 = ContentPath(root, plan.Folder, item7.RelativePath);
							if (File.Exists(text2))
							{
								HashRange(offset + size);
							}
							else
							{
								WriteAtomic(text2, (FileStream output) =>
								{
									while (position < offset + size)
									{
										int num3 = RandomAccess.Read(plan.File.Handle, buffer.AsSpan(0, (int)Math.Min(buffer.Length, offset + size - position)), plan.File.Offset + position);
										if (num3 <= 0)
										{
											throw new EndOfStreamException("The disc image ends early.");
										}
										hash2.AppendData(buffer, 0, num3);
										output.Write(buffer, 0, num3);
										position += num3;
										done += num3;
									}
								});
								list4.Add(text2);
							}
							if (Environment.TickCount64 - tickCount > 100)
							{
								tickCount = Environment.TickCount64;
								Report(stage);
							}
						}
						HashRange(plan.File.Size);
						if (Convert.ToHexString(hash2.GetHashAndReset()).Substring(0, 16) != discFile3.Sha256)
						{
							throw new InvalidDataException("The disc image is damaged: " + plan.Stem + ".afs failed its check. Nothing of it was kept.");
						}
					}
					catch (InvalidDataException)
					{
						foreach (string item8 in list4)
						{
							try
							{
								File.Delete(item8);
							}
							catch (Exception ex2) when ((ex2 is IOException || ex2 is UnauthorizedAccessException) ? true : false)
							{
							}
						}
						throw;
					}
				}
				finally
				{
					if (hash2 != null)
					{
						((IDisposable)hash2).Dispose();
					}
				}
				void HashRange(long until)
				{
					while (position < until)
					{
						int num3 = RandomAccess.Read(plan.File.Handle, buffer.AsSpan(0, (int)Math.Min(buffer.Length, until - position)), plan.File.Offset + position);
						if (num3 <= 0)
						{
							throw new EndOfStreamException("The disc image ends early.");
						}
						hash2.AppendData(buffer, 0, num3);
						position += num3;
						done += num3;
					}
				}
			}
			string text3 = AssetPath(root, discFile.Path);
			if (!File.Exists(text3))
			{
				WriteAtomic(text3, (FileStream output) =>
				{
					int num4;
					for (long num3 = 0L; num3 < xex.Size; num3 += num4)
					{
						num4 = RandomAccess.Read(xex.Handle, buffer.AsSpan(0, (int)Math.Min(buffer.Length, xex.Size - num3)), xex.Offset + num3);
						if (num4 <= 0)
						{
							throw new EndOfStreamException("The disc image ends early.");
						}
						output.Write(buffer, 0, num4);
					}
				});
			}
			done = total;
			Report("Game installed");
			int value2 = list.Sum(((string Stem, string Folder, SourceFile File, List<LooseEntry> Entries, (long Offset, long Size)[] Table) p) => p.Entries.Count) + Disc.Length - Packs.Length;
			return $"installed from {source.Kind}: {value2} files";
		}
		void Report(string stage2)
		{
			progress?.Report(new Progress(stage2, Math.Min(1.0, (double)done / (double)total)));
		}
	}

	private static string AssetPath(string root, string discPath)
	{
		return Path.Combine(root, "assets", Path.Combine(discPath.Split('/')));
	}

	private static string ContentPath(string root, string folder, string relative)
	{
		return Path.Combine(root, "content", folder, Path.Combine(relative.Split('/')));
	}

	private static void WriteAtomic(string target, Action<FileStream> write)
	{
		Directory.CreateDirectory(Path.GetDirectoryName(target));
		string text = target + ".part";
		try
		{
			using (FileStream obj = new FileStream(text, FileMode.Create, FileAccess.Write, FileShare.None, 1048576))
			{
				write(obj);
			}
			File.Move(text, target);
		}
		catch
		{
			try
			{
				if (File.Exists(text))
				{
					File.Delete(text);
				}
			}
			catch (Exception ex) when ((ex is IOException || ex is UnauthorizedAccessException) ? true : false)
			{
			}
			throw;
		}
	}

	public static int Test(string source, string root, string report)
	{
		DateTime now = DateTime.Now;
		List<string> lines = new List<string>
		{
			"source: " + source,
			"root: " + root,
			$"installed before: {IsInstalled(root)}"
		};
		try
		{
			int last = -1;
			string text = Install(source, root, new SyncProgress((Progress p) =>
			{
				int num = (int)(p.Share * 100.0);
				if (num / 10 != last / 10)
				{
					last = num;
					lines.Add($"  {num}% {p.Stage}");
				}
			}), CancellationToken.None);
			lines.Add("result: " + text);
			lines.Add($"installed after: {IsInstalled(root)}");
			lines.Add($"time: {(DateTime.Now - now).TotalSeconds:F0} s");
			File.WriteAllLines(report, lines);
			return 0;
		}
		catch (Exception ex)
		{
			lines.Add("FAILED: " + ex.GetType().Name + ": " + ex.Message);
			lines.Add($"installed after: {IsInstalled(root)}");
			File.WriteAllLines(report, lines);
			return 1;
		}
	}
}
