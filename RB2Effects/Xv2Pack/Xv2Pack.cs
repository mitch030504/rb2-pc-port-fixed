using System.Buffers.Binary;
using System.Text;

/// <summary>
/// Independent reader for .xv2pack, written from the format that RB2Effects.dll accepts.
/// Little-endian: "XV2P", u32 version (1), i32 entry count, u32 unused; then per entry
/// u16 name length, UTF-8 name, i64 offset from the start of the file, i64 size.
/// </summary>
public sealed class Xv2Pack
{
    const int HeaderSize = 16;
    readonly Dictionary<string, ReadOnlyMemory<byte>> files = new(StringComparer.OrdinalIgnoreCase);

    public IReadOnlyDictionary<string, ReadOnlyMemory<byte>> Files => files;
    public EffectScript Script { get; private set; } = null!;
    /// <summary>Names that have both program/NAME.vs and program/NAME.ps.</summary>
    public List<string> Programs { get; } = [];
    /// <summary>Names under texture/, with their extension.</summary>
    public List<string> Textures { get; } = [];

    public static Xv2Pack Read(byte[] data)
    {
        if (data.Length < HeaderSize || !data.AsSpan(0, 4).SequenceEqual("XV2P"u8))
            throw new InvalidDataException("Not an .xv2pack file.");
        int version = BinaryPrimitives.ReadInt32LittleEndian(data.AsSpan(4));
        if (version != 1) throw new InvalidDataException($"Unsupported .xv2pack version {version}.");

        var pack = new Xv2Pack();
        int count = BinaryPrimitives.ReadInt32LittleEndian(data.AsSpan(8));
        int at = HeaderSize;
        for (int i = 0; i < count; i++)
        {
            int length = BinaryPrimitives.ReadUInt16LittleEndian(Take(data, ref at, 2));
            string name = Encoding.UTF8.GetString(Take(data, ref at, length));
            long offset = BinaryPrimitives.ReadInt64LittleEndian(Take(data, ref at, 8));
            long size = BinaryPrimitives.ReadInt64LittleEndian(Take(data, ref at, 8));
            if (offset < 0 || size < 0 || offset > data.Length - size)
                throw new InvalidDataException($"Entry '{name}' is outside the file.");
            pack.files[name] = data.AsMemory((int)offset, (int)size);
        }
        if (!pack.files.TryGetValue("script.json", out ReadOnlyMemory<byte> script))
            throw new InvalidDataException("The pack has no script.json.");
        pack.Script = EffectScript.Read(script);

        // Callers address programs and textures by index, so the order is part of the contract.
        foreach (string name in pack.files.Keys.Order(StringComparer.Ordinal))
        {
            if (name.StartsWith("texture/", StringComparison.Ordinal)) pack.Textures.Add(name[8..]);
            else if (name.StartsWith("program/", StringComparison.Ordinal) && name.EndsWith(".vs", StringComparison.Ordinal)
                     && pack.files.ContainsKey(name[..^3] + ".ps")) pack.Programs.Add(name[8..^3]);
        }
        return pack;
    }

    /// <summary>Effect lists that cannot be read, themselves or the banks they share, as "NAME: why", and the names of banks that are missing.</summary>
    public List<string> Problems()
    {
        var problems = new List<string>();
        foreach (string name in files.Keys.Where(f => f.EndsWith(".eepk")))
            try
            {
                foreach (EffectList.Container c in EffectList.Read(files[name].ToArray()).Containers)
                    for (int i = 0; i < c.SharedFiles.Count; i++)
                    {
                        // Texture bank, material bank, second texture bank, in the folder of the .eepk.
                        if (c.SharedFiles[i] is not { } bank) continue;
                        string path = name[..(name.LastIndexOf('/') + 1)] + bank;
                        if (!files.TryGetValue(path, out ReadOnlyMemory<byte> data)) problems.Add(path);
                        else if (i == 1) MaterialBank.Read(data.ToArray());
                        else TextureBank.Read(data.ToArray());
                    }
            }
            catch (InvalidDataException e) { problems.Add($"{name}: {e.Message}"); }
        return problems;
    }

    static ReadOnlySpan<byte> Take(byte[] data, ref int at, int length)
    {
        if (length > data.Length - at) throw new InvalidDataException("The entry table is cut short.");
        at += length;
        return data.AsSpan(at - length, length);
    }
}
