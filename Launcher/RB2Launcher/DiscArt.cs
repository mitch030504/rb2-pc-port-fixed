#nullable enable
using System;
using System.Buffers.Binary;
using System.IO;
using System.Text;

namespace RB2Launcher;

/// <summary>The game's own pictures for the launcher and the mod manager, from the player's disc. No download has them.
/// All positions are those of the first USA release, the only one the port takes.</summary>
public static class DiscArt
{
	public const int LogoWidth = 512, LogoHeight = 256;

	/// <summary>The dashboard's background picture (1920 x 1080) and the title's icon, from nxeart: a package of 4 KB blocks.</summary>
	public static (byte[] Background, byte[] Icon) Dashboard(byte[] package)
	{
		const int entry = 0xC040;  // of nxebg.jpg in the list of files
		if (!package.AsSpan(0, 4).SequenceEqual("PIRS"u8) || !package.AsSpan(entry, 9).SequenceEqual("nxebg.jpg"u8)) throw new InvalidDataException("nxeart is not the expected package.");
		int block = package[entry + 0x2F] | package[entry + 0x30] << 8 | package[entry + 0x31] << 16;
		byte[] background = new byte[Big(package, entry + 0x34)];
		for (int at = 0; at < background.Length; at += 4096, block++)
			package.AsSpan(0xC000 + (block + (block >= 170 ? 2 : 0)) * 4096, Math.Min(4096, background.Length - at)).CopyTo(background.AsSpan(at));  // two blocks of checksums after 170
		return (background, package.AsSpan(0x171A, Big(package, 0x1712)).ToArray());
	}

	/// <summary>The logo of the loading screen as rows of blue, green, red, alpha. `packed` is file 37 of st_pack_boot_pt_x360.afs.</summary>
	public static byte[] Logo(byte[] packed)
	{
		byte[] textures = Part(Part(Unpack(packed), "loading_game_US_v.pak"), "simple_loading_US.vram");
		return Decode(textures.AsSpan(0x20000, LogoWidth * LogoHeight), LogoWidth, LogoHeight);
	}

	private static int Big(ReadOnlySpan<byte> data, int at) => BinaryPrimitives.ReadInt32BigEndian(data[at..]);

	/// <summary>One file out of an STPK, a list of files.</summary>
	private static byte[] Part(byte[] data, string name)
	{
		if (!data.AsSpan(0, 4).SequenceEqual("STPK"u8)) throw new InvalidDataException("Not a packed file.");
		for (int i = 0, entry = 16; i < Big(data, 8); i++, entry += 48)
			if (Encoding.ASCII.GetString(data, entry + 16, 32).TrimEnd('\0') == name) return data.AsSpan(Big(data, entry), Big(data, entry + 4)).ToArray();
		throw new InvalidDataException(name + " is not in the packed file.");
	}

	/// <summary>Unpacks an STPZ, as PortNative/packed_file.cpp does.</summary>
	internal static byte[] Unpack(byte[] data)
	{
		if (!data.AsSpan(0, 4).SequenceEqual("STPZ"u8)) return data;
		bool big = data.AsSpan(16, 4).SequenceEqual("SCD0"u8);
		int Number(int at) => big ? Big(data, at) : BinaryPrimitives.ReadInt32LittleEndian(data.AsSpan(at));
		byte[] unpacked = new byte[Number(20)];
		for (int block = 32, to = 0; to < unpacked.Length; block += Number(block + 8))
		{
			if (Number(block + 8) <= 16) throw new InvalidDataException("A block of the packed file is damaged.");
			for (int at = block + 16, end = block + Number(block + 8); at < end;)
			{
				int token = data[at++], count = token >> 1;
				if ((token & 1) != 0)
					for (int back = data[at++]; count > 0; count--, to++) unpacked[to] = unpacked[to - back];
				else
				{
					data.AsSpan(at, count).CopyTo(unpacked.AsSpan(to));
					at += count;
					to += count;
				}
			}
		}
		return unpacked;
	}

	/// <summary>Where the console keeps the 16 bytes for a square of 4 x 4 pixels, in a picture that is `width` squares wide.</summary>
	internal static int Place(int x, int y, int width)
	{
		int inner = ((x & 7) + (y & 14) * 4) << 4;
		int part = ((y & 1) << 4 | inner & 15) + (inner & ~15) * 2 + (((width + 31) / 32 * (y / 32) + x / 32) << 11);
		return (part & 0x3F | ((x >> 3) + (y >> 2 & 2)) * 0x40 & 0xFF | (y & 16) << 7) + (part & ~0x1FF) * 8 + (part & 0x1C0) * 4;
	}

	/// <summary>DXT5, with the two bytes of every number swapped.</summary>
	private static byte[] Decode(ReadOnlySpan<byte> data, int width, int height)
	{
		byte[] pixels = new byte[width * height * 4];
		Span<byte> b = stackalloc byte[16], alpha = stackalloc byte[8], colors = stackalloc byte[12];
		for (int y = 0; y < height / 4; y++)
			for (int x = 0; x < width / 4; x++)
			{
				ReadOnlySpan<byte> from = data.Slice(Place(x, y, width / 4), 16);
				for (int i = 0; i < 16; i++) b[i] = from[i ^ 1];
				alpha[0] = b[0];
				alpha[1] = b[1];
				int steps = b[0] > b[1] ? 7 : 5;
				for (int i = 1; i < steps; i++) alpha[i + 1] = (byte)(((steps - i) * b[0] + i * b[1]) / steps);
				if (steps == 5) (alpha[6], alpha[7]) = (0, 255);
				for (int i = 0; i < 2; i++)
				{
					int color = b[8 + 2 * i] | b[9 + 2 * i] << 8;
					colors[3 * i] = (byte)((color & 31) * 255 / 31);
					colors[3 * i + 1] = (byte)((color >> 5 & 63) * 255 / 63);
					colors[3 * i + 2] = (byte)((color >> 11) * 255 / 31);
				}
				for (int i = 0; i < 3; i++) (colors[6 + i], colors[9 + i]) = ((byte)((2 * colors[i] + colors[3 + i]) / 3), (byte)((colors[i] + 2 * colors[3 + i]) / 3));
				ulong alphas = BinaryPrimitives.ReadUInt64LittleEndian(b) >> 16;
				uint picks = BinaryPrimitives.ReadUInt32LittleEndian(b[12..]);
				for (int i = 0; i < 16; i++)
				{
					Span<byte> pixel = pixels.AsSpan(((y * 4 + i / 4) * width + x * 4 + i % 4) * 4, 4);
					colors.Slice((int)(picks >> 2 * i & 3) * 3, 3).CopyTo(pixel);
					pixel[3] = alpha[(int)(alphas >> 3 * i & 7)];
				}
			}
		return pixels;
	}
}
