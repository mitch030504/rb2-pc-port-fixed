using System.Buffers.Binary;

/// <summary>DDS reader that yields the same formats and mip levels as RB2Effects.dll. Format numbers are DXGI_FORMAT.</summary>
public sealed record DdsTexture(int Format, int Width, int Height, IReadOnlyList<byte[]> Levels)
{
    const int Bgra8 = 87, Bgrx8 = 88, Rgba8 = 28;
    delegate void Expand(ReadOnlySpan<byte> from, Span<byte> to);

    /// <summary>Null when the DLL would not accept the texture.</summary>
    public static DdsTexture? Read(ReadOnlySpan<byte> file)
    {
        if (file.Length < 128 || !file[..4].SequenceEqual("DDS "u8)) return null;
        int height = Int(file, 12), width = Int(file, 16);
        int count = (Int(file, 8) & 0x20000) != 0 ? Math.Clamp(Int(file, 28), 1, 16) : 1;
        if (width < 1 || height < 1) return null;

        int at = 128;
        if (Layout(file, ref at) is not var (format, block, pixel, expand)) return null;

        var levels = new List<byte[]>();
        for (int i = 0, w = width, h = height; i < count; i++, w = Math.Max(1, w / 2), h = Math.Max(1, h / 2))
        {
            long size = block > 0 ? (w + 3L) / 4 * ((h + 3L) / 4) * block : (long)w * h * pixel;
            if (size > file.Length - at) break;
            ReadOnlySpan<byte> data = file.Slice(at, (int)size);
            at += (int)size;
            if (expand is null) { levels.Add(data.ToArray()); continue; }
            byte[] level = new byte[w * h * 4];
            for (int p = 0; p < w * h; p++) expand(data.Slice(p * pixel, pixel), level.AsSpan(p * 4, 4));
            levels.Add(level);
        }
        return levels.Count == 0 ? null : new DdsTexture(format, width, height, levels);
    }

    // Block is bytes per 4x4 block, or 0 for plain pixels of Pixel bytes.
    static (int Format, int Block, int Pixel, Expand? Expand)? Layout(ReadOnlySpan<byte> file, ref int at)
    {
        int flags = Int(file, 80), bits = Int(file, 88), red = Int(file, 92), alpha = Int(file, 104);
        if ((flags & 0x4) != 0)
        {
            ReadOnlySpan<byte> code = file.Slice(84, 4);
            if (code.SequenceEqual("DXT1"u8)) return (71, 8, 0, null);
            if (code.SequenceEqual("DXT2"u8) || code.SequenceEqual("DXT3"u8)) return (74, 16, 0, null);
            if (code.SequenceEqual("DXT4"u8) || code.SequenceEqual("DXT5"u8)) return (77, 16, 0, null);
            if (code.SequenceEqual("ATI1"u8) || code.SequenceEqual("BC4U"u8)) return (80, 8, 0, null);
            if (code.SequenceEqual("ATI2"u8) || code.SequenceEqual("BC5U"u8)) return (83, 16, 0, null);
            if (code.SequenceEqual("DX10"u8))
            {
                if (file.Length < 148) return null;
                at = 148;
                return Dxgi(Int(file, 128));
            }
            return Int(file, 84) switch { 36 => (11, 0, 8, null), 113 => (10, 0, 8, null), 116 => (2, 0, 16, null), _ => null };
        }
        if ((flags & 0x40) != 0)
            return (bits, red) switch
            {
                (32, 0xff0000) => ((flags & 1) != 0 && alpha != 0 ? Bgra8 : Bgrx8, 0, 4, null),
                (32, 0xff) => (Rgba8, 0, 4, null),
                (24, 0xff0000) => (Bgra8, 0, 3, static (f, t) => Put(t, f[0], f[1], f[2], 255)),
                (24, _) => (Bgra8, 0, 3, static (f, t) => Put(t, f[2], f[1], f[0], 255)),
                (16, 0xf800) => (85, 0, 2, null),
                (16, 0x7c00) => (86, 0, 2, null),
                (16, 0xf00) => (115, 0, 2, null),
                _ => null
            };
        if ((flags & 0x20000) != 0)
            return bits switch
            {
                8 => (Bgra8, 0, 1, static (f, t) => Put(t, f[0], f[0], f[0], 255)),
                16 => (Bgra8, 0, 2, static (f, t) => Put(t, f[0], f[0], f[0], f[1])),
                _ => null
            };
        if ((flags & 0x2) != 0 && bits == 8) return (Bgra8, 0, 1, static (f, t) => Put(t, 0, 0, 0, f[0]));
        return null;
    }

    static (int, int, int, Expand?)? Dxgi(int format) => format switch
    {
        2 => (format, 0, 16, null),
        10 or 11 => (format, 0, 8, null),
        24 or (>= 27 and <= 29) or 87 or 88 or 91 or 93 => (format, 0, 4, null),
        49 or 85 or 86 or 115 => (format, 0, 2, null),
        61 or 65 => (format, 0, 1, null),
        (>= 70 and <= 72) or (>= 79 and <= 81) => (format, 8, 0, null),
        (>= 73 and <= 78) or (>= 82 and <= 84) or (>= 94 and <= 99) => (format, 16, 0, null),
        _ => null
    };

    static void Put(Span<byte> to, byte b, byte g, byte r, byte a) { to[0] = b; to[1] = g; to[2] = r; to[3] = a; }
    static int Int(ReadOnlySpan<byte> file, int at) => BinaryPrimitives.ReadInt32LittleEndian(file[at..]);
}
