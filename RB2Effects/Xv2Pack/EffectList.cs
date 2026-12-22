using System.Buffers.Binary;
using System.Text;

/// <summary>Reader for .eepk effect lists. Offsets inside a record are relative to that record.</summary>
public sealed class EffectList
{
    /// <summary>One asset: the files that make it up. A null name is an unused slot.</summary>
    public sealed record Asset(IReadOnlyList<string?> Files);
    /// <summary>Assets of one type, with the texture and material banks they share.</summary>
    public sealed record Container(int Type, IReadOnlyList<string?> SharedFiles, IReadOnlyList<Asset> Assets);
    /// <summary>One asset played by an effect. Raw keeps all 100 bytes, as most fields are not understood yet.</summary>
    public sealed record Part(int AssetIndex, int AssetType, string Bone, byte[] Raw);
    public sealed record Effect(int Slot, int Id, IReadOnlyList<Part> Parts);

    const int ContainerSize = 48, AssetSize = 12, PartSize = 100;

    public int Version { get; private init; }
    public List<Container> Containers { get; } = [];
    public List<Effect> Effects { get; } = [];

    public static EffectList Read(byte[] file)
    {
        if (file.Length < 24 || !file.AsSpan(0, 4).SequenceEqual("#EPK"u8)) throw new InvalidDataException("Not an .eepk file.");
        try { return Parse(file); }
        catch (ArgumentOutOfRangeException e) { throw new InvalidDataException("The .eepk points outside the file.", e); }
    }

    static EffectList Parse(byte[] file)
    {
        var list = new EffectList { Version = I32(8) };
        int containers = I32(16), effects = I32(20);
        for (int i = 0; i < U16(12); i++)
        {
            int at = containers + i * ContainerSize;
            string?[] shared = [Name(at, I32(at + 36)), Name(at, I32(at + 40)), Name(at, I32(at + 44))];
            var assets = new List<Asset>();
            for (int k = 0, first = at + I32(at + 32); k < U16(at + 30); k++)
            {
                int asset = first + k * AssetSize, names = I32(asset + 8);
                var files = new string?[Slice(asset + 3, 1)[0]];
                if (names != 0) for (int n = 0; n < files.Length; n++) files[n] = Name(asset, I32(asset + names + n * 4));
                assets.Add(new Asset(files));
            }
            list.Containers.Add(new Container(U16(at + 16), shared, assets));
        }
        for (int slot = 0; slot < U16(14); slot++)
        {
            int at = I32(effects + slot * 4);
            if (at == 0) continue; // unused slot
            var parts = new List<Part>();
            for (int k = 0, first = at + I32(at + 12); k < U16(at + 10); k++)
            {
                int part = first + k * PartSize;
                parts.Add(new Part(U16(part), Slice(part + 2, 1)[0], Name(part, I32(part + 96)) ?? "", Slice(part, PartSize).ToArray()));
            }
            list.Effects.Add(new Effect(slot, U16(at), parts));
        }
        return list;

        ReadOnlySpan<byte> Slice(int at, int size) => file.AsSpan(at, size);
        int I32(int at) => BinaryPrimitives.ReadInt32LittleEndian(Slice(at, 4));
        int U16(int at) => BinaryPrimitives.ReadUInt16LittleEndian(Slice(at, 2));
        string? Name(int record, int offset)
        {
            if (offset == 0) return null;
            ReadOnlySpan<byte> rest = file.AsSpan(record + offset);
            int end = rest.IndexOf((byte)0);
            return end < 0 ? throw new InvalidDataException("A name in the .eepk has no end.") : Encoding.ASCII.GetString(rest[..end]);
        }
    }
}
