using System.Buffers.Binary;
using System.Text;

/// <summary>Reader for .emm material banks.</summary>
public static class MaterialBank
{
    public sealed record Material(string Shader, Dictionary<string, float> Parameters);

    const int NameSize = 32, HeadSize = 68, ParameterSize = 40;

    /// <summary>Anything that is not an .emm gives an empty bank, as it does in the DLL.</summary>
    public static Dictionary<string, Material> Read(byte[] file)
    {
        try { return Parse(file); }
        catch (ArgumentOutOfRangeException e) { throw new InvalidDataException("The .emm points outside the file.", e); }
    }

    /// <summary>The name in every slot, null for an unused one. Trails refer to materials by slot.</summary>
    public static string?[] Slots(byte[] file)
    {
        if (file.Length < 16 || !file.AsSpan(0, 4).SequenceEqual("#EMM"u8)) return [];
        int I32(int at) => BinaryPrimitives.ReadInt32LittleEndian(file.AsSpan(at));
        int table = I32(12), count = table >= 0 && table + 4 <= file.Length ? I32(table) : -1;
        if (count < 0 || table + 4 + count * 4L > file.Length) return [];
        return [.. Enumerable.Range(0, count).Select(i => I32(table + 4 + i * 4) is not 0 and var at && at + (short)table + NameSize <= file.Length
            ? Encoding.ASCII.GetString(file, at + (short)table, NameSize).Split('\0')[0] : null)];
    }

    static Dictionary<string, Material> Parse(byte[] file)
    {
        var bank = new Dictionary<string, Material>(StringComparer.OrdinalIgnoreCase);
        if (file.Length < 16 || !file.AsSpan(0, 4).SequenceEqual("#EMM"u8)) return bank;
        int table = I32(12);
        uint count = (uint)I32(table);
        for (int i = 0; i < count; i++)
        {
            int at = I32(table + 4 + i * 4);
            if (at == 0) continue; // unused slot
            at += (short)table;
            if (at + HeadSize > file.Length) continue;
            var values = new Dictionary<string, float>();
            for (int p = at + HeadSize, left = BinaryPrimitives.ReadUInt16LittleEndian(file.AsSpan(at + 64)); left > 0 && p + ParameterSize <= file.Length; p += ParameterSize, left--)
                values[Name(p)] = I32(p + 32) is 0 or 0x20002 ? BitConverter.Int32BitsToSingle(I32(p + 36)) : I32(p + 36);
            bank[Name(at)] = new Material(Name(at + NameSize), values);
        }
        return bank;

        int I32(int at) => BinaryPrimitives.ReadInt32LittleEndian(file.AsSpan(at));
        string Name(int at) => Encoding.ASCII.GetString(file, at, NameSize).Split('\0')[0];
    }
}
