using System.Buffers.Binary;
using System.IO.Compression;
using System.Text;

/// <summary>Reader for .emb texture banks, plain (#EMB) or deflated (#EMZ).</summary>
public static class TextureBank
{
    public sealed record Entry(string Name, byte[] Data);

    /// <summary>A file under 32 bytes counts as an empty bank, as it does in the DLL.</summary>
    public static List<Entry> Read(byte[] file)
    {
        try { return Parse(file); }
        catch (ArgumentOutOfRangeException e) { throw new InvalidDataException("The .emb points outside the file.", e); }
    }

    static List<Entry> Parse(byte[] file)
    {
        if (file.Length >= 16 && file.AsSpan(0, 4).SequenceEqual("#EMZ"u8)) file = Inflate(file);
        var bank = new List<Entry>();
        if (file.Length < 32) return bank;
        if (!file.AsSpan(0, 4).SequenceEqual("#EMB"u8)) throw new InvalidDataException("Not an .emb file.");
        int count = I32(12), entries = I32(24), names = I32(28);
        for (int i = 0; i < count; i++)
        {
            int entry = entries + i * 8; // data offset is relative to the entry
            string name = names == 0 ? $"DATA{i}.dds" : Name(I32(names + i * 4));
            bank.Add(new Entry(name, file.AsSpan(entry + I32(entry), I32(entry + 4)).ToArray()));
        }
        return bank;

        int I32(int at) => BinaryPrimitives.ReadInt32LittleEndian(file.AsSpan(at));
        string Name(int at)
        {
            ReadOnlySpan<byte> rest = file.AsSpan(at);
            int end = rest.IndexOf((byte)0);
            string name = at == 0 ? "" : Encoding.ASCII.GetString(end < 0 ? rest : rest[..end]);
            return string.IsNullOrWhiteSpace(name) ? "NULL" : name;
        }
    }

    // ponytail: no size limit on the inflated data, like the DLL; add one before reading files from strangers in a service.
    static byte[] Inflate(byte[] file)
    {
        int start = BinaryPrimitives.ReadInt32LittleEndian(file.AsSpan(12));
        if (start < 0 || start > file.Length) throw new InvalidDataException("The .emb points outside the file.");
        using var from = new DeflateStream(new MemoryStream(file, start, file.Length - start), CompressionMode.Decompress);
        using var to = new MemoryStream();
        from.CopyTo(to);
        return to.ToArray();
    }
}
