using System.IO.Compression;
using System.Text;

/// <summary>Generated .emb and .emm files, good and damaged, used to compare with RB2Effects.dll.</summary>
static class BankSamples
{
    public static IEnumerable<(string Name, byte[] Data)> All()
    {
        byte[] emb = Emb(["a.dds", "", " \t", "caf\u00e9.dds", "last"]), plain = Emb(new string?[12]);
        yield return ("names.emb", emb);
        yield return ("nonames.emb", plain);
        yield return ("nonul.emb", emb[..^1]);
        yield return ("tiny.emb", emb[..31]);
        yield return ("cut.emb", plain[..^1]);
        yield return ("magic.emb", Set(emb, 0, 0));
        yield return ("nocount.emb", Set(emb, 12, -1));
        yield return ("table.emb", Set(emb, 24, 1 << 20));
        yield return ("nametable.emb", Set(emb, 28, -8));
        yield return ("nameend.emb", Set(emb, 32 + 5 * 8, emb.Length));
        yield return ("nameout.emb", Set(emb, 32 + 5 * 8, emb.Length + 1));
        yield return ("negsize.emb", Set(emb, 36, -1));
        yield return ("deflated.emb", Emz(emb));
        yield return ("deflatedbad.emb", Set(Emz(emb), 16, -1));
        yield return ("deflatedout.emb", Set(Emz(emb), 12, 1 << 20));

        byte[] emm = Emm();
        yield return ("good.emm", emm);
        yield return ("cut.emm", emm[..^1]);
        yield return ("cuthead.emm", emm[..(emm.Length - 84)]);
        yield return ("tiny.emm", emm[..15]);
        yield return ("magic.emm", Set(emm, 0, 0));
        yield return ("table.emm", Set(emm, 12, 1 << 20));
        yield return ("count.emm", Set(emm, 16, 1 << 20));
        yield return ("nocount.emm", Set(emm, 16, 0));
        yield return ("negative.emm", Set(emm, 20, -40));
    }

    static byte[] Set(byte[] data, int at, int value) { data = [.. data]; BitConverter.TryWriteBytes(data.AsSpan(at), value); return data; }

    static byte[] Emb(string?[] names)
    {
        bool named = names[0] is not null;
        int data = 32 + names.Length * (named ? 12 : 8), text = data + names.Sum(n => 3) + 3 * (names.Length - 1);
        byte[][] texts = [.. names.Select(n => Encoding.UTF8.GetBytes((n ?? "") + "\0"))];
        byte[] d = new byte[named ? text + texts.Sum(t => t.Length) : text];
        void I(int at, int v) => BitConverter.TryWriteBytes(d.AsSpan(at), v);
        "#EMB"u8.CopyTo(d); I(12, names.Length); I(24, 32); if (named) I(28, 32 + names.Length * 8);
        for (int i = 0, to = text; i < names.Length; i++)
        {
            int size = i == 1 ? 0 : 3; // one empty entry
            I(32 + i * 8, data + i * 6 - (32 + i * 8)); I(36 + i * 8, size);
            for (int k = 0; k < size; k++) d[data + i * 6 + k] = (byte)(i * 16 + k);
            if (!named) continue;
            I(32 + names.Length * 8 + i * 4, i == 1 ? 0 : to); texts[i].CopyTo(d, to); to += texts[i].Length;
        }
        return d;
    }

    static byte[] Emz(byte[] emb)
    {
        var to = new MemoryStream();
        to.Write("#EMZ"u8); to.Write(new byte[4]); to.Write(BitConverter.GetBytes(emb.Length)); to.Write(BitConverter.GetBytes(16));
        using (var z = new DeflateStream(to, CompressionLevel.Optimal, leaveOpen: true)) z.Write(emb);
        return to.ToArray();
    }

    static byte[] Emm() => Emm(
        [
            ("MAT_a", "Shader_A", [("Float", 0, BitConverter.SingleToInt32Bits(1.5f)), ("Int", 0x10001, -7), ("Big", 1, 123456789), ("Tagged", 0x20002, BitConverter.SingleToInt32Bits(-0.25f)), ("Twice", 1, 1), ("Twice", 1, 2)]),
            ("exactly_thirty_two_characters_ok", "caf\u00e9", []),
            ("mat_A", "Replaced", [("float", 1, 3), ("Float", 1, 4)]),
        ]);

    internal static byte[] Emm((string Name, string Shader, (string, int, int)[] Values)[] materials)
    {
        const int table = 16;
        byte[] d = new byte[table + 4 + 4 * 4 + materials.Sum(m => 68 + m.Values.Length * 40)];
        void I(int at, int v) => BitConverter.TryWriteBytes(d.AsSpan(at), v);
        "#EMM"u8.CopyTo(d); I(12, table); I(table, 4); // the last slot stays unused
        for (int i = 0, at = table + 20; i < materials.Length; i++)
        {
            var (name, shader, values) = materials[i];
            I(table + 4 + i * 4, at - table);
            Encoding.UTF8.GetBytes(name, d.AsSpan(at)); Encoding.UTF8.GetBytes(shader, d.AsSpan(at + 32));
            I(at + 64, values.Length); at += 68;
            foreach (var (key, type, value) in values) { Encoding.UTF8.GetBytes(key, d.AsSpan(at)); I(at + 32, type); I(at + 36, value); at += 40; }
        }
        return d;
    }
}
