using System.Text;

// Xv2Pack FILE...        list packs, and the contents of loose .eepk, .emb, .emm, .ema, .emo, .bsa, .emp, .etr and .json files
// Xv2Pack --make-tests DIR   write the sample packs used to compare with RB2Effects.dll
if (args is ["--make-tests", var dir])
{
    Directory.CreateDirectory(dir);
    (string, byte[])[] good = [("script.json", """{"id2":0,"anchors":[],"items":[]}"""u8.ToArray()), ("program/b.vs", [1, 2, 3, 4]), ("program/b.ps", [5, 6, 7, 8, 9, 10, 11, 12]),
        ("program/lonely.vs", [1, 1, 1, 1]), ("texture/t.dds", new byte[16]), ("program/a.vs", [9, 9, 9, 9]), ("program/a.ps", [8, 8, 8, 8]), ("other.bin", [])];
    byte[] ok = Build(good);
    Save("good", ok);
    Save("case", Build([good[0], ("program/x.vs", [1]), ("PROGRAM/X.VS", [2]), ("Program/X.ps", [3]), ("program/y.vs", [4]), ("program/Y.PS", [5]), ("TEXTURE/q.dds", []), ("SCRIPT.json", good[0].Item2)]));
    byte tag = 0;
    Save("order", Build([good[0], .. new[] { "b", "a", "C", "a-b", "a_b", "B2", "aB", "\u00e9" }.SelectMany(n =>
        new[] { ($"program/{n}.vs", new byte[] { ++tag, 0, 0, 0 }), ($"program/{n}.ps", new byte[] { tag, 0, 0, 1 }) })]));
    Save("textures", Build([good[0], .. DdsSamples.All().Select(t => ("texture/" + t.Name, t.Data))]));
    byte[] eepk = EepkSample();
    EffectList list = EffectList.Read(eepk);
    if (list is not { Version: 7, Containers: [{ Type: 1, SharedFiles: ["a.emb", null, "b.emm"], Assets: [{ Files: ["x.emp", null] }] }], Effects: [{ Slot: 1, Id: 42, Parts: [{ AssetIndex: 3, AssetType: 1, Bone: "b_Head" }] }] })
        throw new Exception("The .eepk reader returned wrong values.");
    File.WriteAllBytes(Path.Combine(dir, "good.eepk"), eepk);
    foreach (var (name, data) in ModelSamples.All()) File.WriteAllBytes(Path.Combine(dir, name), data);
    foreach (var (name, data) in BankSamples.All())
    {
        File.WriteAllBytes(Path.Combine(dir, name), data);
        byte[] user = EepkSample(emm: name.EndsWith(".emm"));
        Save("eepk_" + name.Replace('.', '_'), Build([("script.json", """{"id2":0,"anchors":[],"items":[],"eepks":["fx/fx.eepk"]}"""u8.ToArray()), ("fx/fx.eepk", user), ("fx/a.emb", data), ("fx/a.emm", data)]));
    }
    void Eepk(string name, byte[] data) => Save("eepk_" + name, Build([("script.json", """{"id2":0,"anchors":[],"items":[],"eepks":["fx/fx.eepk"]}"""u8.ToArray()), ("fx/fx.eepk", data)]));
    Eepk("good", eepk);
    Eepk("magic", Patch(eepk, 1, (byte)'X'));
    Eepk("short", eepk[..23]);
    Eepk("containers", Patch(eepk, 18, 9));
    Eepk("effects", Patch(eepk, 22, 9));
    Eepk("noend", eepk[..^1]);
    Eepk("cutpart", eepk[..180]);
    for (int seed = 0; seed < 8; seed++) Save("run_" + seed, Build([("script.json", Encoding.UTF8.GetBytes(ScriptSamples.Run(seed))), ("fx/none.eepk", Patch(eepk, 110, 0)), ("fx/bad.eepk", [1, 2])]));
    for (int seed = 0; seed < EffectSamples.Count; seed++) Save("play_" + seed, Build(EffectSamples.Pack(seed)));
    for (int seed = 0; seed < EffectSamples.DrawCount; seed++) Save("draw_" + seed, Build(EffectSamples.Pack(seed, draw: true)));
    Save("empty", []);
    Save("magic", Patch(ok, 0, (byte)'Y'));
    Save("version", Patch(ok, 4, 2));
    Save("noscript", Build(good[1..]));
    Save("badscript", Build([("script.json", "{}"u8.ToArray()), .. good[1..]]));
    foreach (var (name, json) in ScriptSamples.All()) File.WriteAllText(Path.Combine(dir, name + ".json"), json);
    Save("outside", Build(good, shift: 1 << 20));
    Save("cut", ok[..40]);
    return 0;

    void Save(string name, byte[] data) => File.WriteAllBytes(Path.Combine(dir, name + ".xv2pack"), data);
    // Container at 24, asset at 72, its name table at 84, effect table at 92, effect at 100, part at 116, names from 216.
    static byte[] EepkSample(bool emm = false)
    {
        byte[] d = new byte[216 + 27];
        void I(int at, int v) => BitConverter.TryWriteBytes(d.AsSpan(at), v);
        void U(int at, int v) => BitConverter.TryWriteBytes(d.AsSpan(at), (ushort)v);
        "#EPK"u8.CopyTo(d); I(8, 7); U(12, 1); U(14, 2); I(16, 24); I(20, 92);
        U(24 + 16, 1); U(24 + 30, 1); I(24 + 32, 48); I(24 + 36, 216 - 24); I(24 + 44, 222 - 24);
        d[72 + 3] = 2; I(72 + 8, 12); I(84, 228 - 72);
        I(96, 100); U(100, 42); U(110, 1); I(112, 16);
        U(116, 3); d[118] = 1; I(116 + 96, 236 - 116);
        "a.emb\0b.emm\0x.emp\0\0\0b_Head\0"u8.CopyTo(d.AsSpan(216));
        if (emm) { I(24 + 40, 216 - 24); I(24 + 36, 0); d[220] = (byte)'m'; } // name the file as material bank instead
        return d;
    }
    static byte[] Patch(byte[] data, int at, byte value) { data = [.. data]; data[at] = value; return data; }
    static byte[] Build((string Name, byte[] Data)[] entries, long shift = 0)
    {
        using var stream = new MemoryStream();
        using var w = new BinaryWriter(stream);
        w.Write("XV2P"u8); w.Write(1); w.Write(entries.Length); w.Write(0);
        long at = 16 + entries.Sum(e => 18L + Encoding.UTF8.GetByteCount(e.Name));
        foreach (var (name, data) in entries)
        {
            byte[] text = Encoding.UTF8.GetBytes(name);
            w.Write((ushort)text.Length); w.Write(text); w.Write(at + shift); w.Write((long)data.Length);
            at += data.Length;
        }
        foreach (var (_, data) in entries) w.Write(data);
        w.Flush();
        return stream.ToArray();
    }
}
foreach (string path in args)
{
    string name = Path.GetFileName(path).Replace(".xv2pack", "");
    try
    {
        if (Path.GetExtension(path) is ".eepk" or ".emb" or ".emm" or ".ema" or ".emo" or ".bsa" or ".emp" or ".etr" or ".json")
        {
            string[] lines = [.. Dump.File(path)];
            Console.WriteLine($"{Path.GetFileName(path)}:");
            foreach (string line in lines) Console.WriteLine("  " + line);
            continue;
        }
        Xv2Pack pack = Xv2Pack.Read(File.ReadAllBytes(path));
        if (!name.StartsWith("run_") && pack.Problems().Find(p => p.Contains(".eepk:")) is { } problem) throw new InvalidDataException(problem);
        string programs = string.Join(" ", pack.Programs.Select(p => Hex($"program/{p}.vs") + "/" + Hex($"program/{p}.ps")));
        Console.WriteLine($"{name}: ok programs={pack.Programs.Count} textures={pack.Textures.Count} {programs}");
        if (name.StartsWith("run_"))
        {
            // The same calls as in compare_with_dll.cpp.
            var run = new EffectRun(pack, 1);
            for (int t = 0; t < 120; t++)
            {
                if (t % 7 == 0) run.Event(t / 7 % 4);
                run.Step(t % 11 == 10 ? 12.5f : t % 13 == 0 ? -1 : 0.25f + t % 3 * 0.75f);
                Console.WriteLine("  " + run.Info);
            }
        }
        if (name.StartsWith("play_") || name.StartsWith("draw_")) foreach (string line in EffectSamples.Play(pack, name.StartsWith("draw_"))) Console.WriteLine("  " + line);
        if (name == "textures") foreach (string t in pack.Textures) Console.WriteLine("  " + Describe(DdsTexture.Read(pack.Files["texture/" + t].Span)));
        string Hex(string file) => Convert.ToHexString(pack.Files[file].Span);
    }
    catch (InvalidDataException e) { Console.WriteLine($"{name}: rejected ({e.Message})"); }
}
return 0;

static string Describe(DdsTexture? t) => t is null ? "none"
    : $"format={t.Format} {t.Width}x{t.Height} levels={t.Levels.Count} {string.Join(" ", t.Levels.Select(l => l.Length + ":" + Dump.Fnv(l)))}";

static class DdsSamples
{
    public static IEnumerable<(string Name, byte[] Data)> All()
    {
        int n = 0;
        foreach (string code in new[] { "DXT1", "DXT2", "DXT3", "DXT4", "DXT5", "ATI1", "BC4U", "ATI2", "BC5U", "NOPE" })
            yield return Make(4, BitConverter.ToInt32(Encoding.ASCII.GetBytes(code)), 0, 0, 0, 10, 6, 4);
        foreach (int code in new[] { 36, 113, 116, 5 }) yield return Make(4, code, 0, 0, 0, 3, 5, 2);
        foreach (var (flags, bits, red, alpha) in new[] { (0x41, 32, 0xff0000, unchecked((int)0xff000000)), (0x40, 32, 0xff0000, 0), (0x40, 32, 0xff0000, 1), (0x41, 32, 0xff, 0), (0x40, 32, 0xff00, 0),
            (0x40, 24, 0xff0000, 0), (0x40, 24, 0xff, 0), (0x40, 16, 0xf800, 0), (0x40, 16, 0x7c00, 0), (0x40, 16, 0xf00, 0), (0x40, 16, 1, 0), (0x20000, 8, 0, 0), (0x20001, 16, 0, 0), (0x20000, 32, 0, 0), (2, 8, 0, 0), (2, 16, 0, 0), (0, 32, 0xff, 0) })
            yield return Make(flags, 0, bits, red, alpha, 5, 3, 3);
        for (int f = 0; f < 120; f++) yield return Make(4, 0x30315844, 0, 0, 0, 6, 7, 3, f);
        yield return Make(4, 0x31545844, 0, 0, 0, 0, 4, 1);
        yield return Make(4, 0x31545844, 0, 0, 0, 1, 1, 40);
        yield return Make(4, 0x31545844, 0, 0, 0, 16, 16, 5, cut: 150);
        yield return Make(4, 0x31545844, 0, 0, 0, 16, 16, 5, cut: 20);
        yield return Make(4, 0x31545844, 0, 0, 0, 16, 16, 5, mipFlag: false);
        yield return ("zz", new byte[127]);

        (string, byte[]) Make(int flags, int code, int bits, int red, int alpha, int w, int h, int mips, int dxgi = -1, int cut = 9000, bool mipFlag = true)
        {
            int head = dxgi >= 0 ? 148 : 128;
            byte[] d = new byte[head + cut];
            new Random(n).NextBytes(d.AsSpan(head));
            "DDS "u8.CopyTo(d);
            void Set(int at, int v) => BitConverter.TryWriteBytes(d.AsSpan(at), v);
            Set(8, mipFlag ? 0x20000 : 0); Set(12, h); Set(16, w); Set(28, mips);
            Set(80, flags); Set(84, code); Set(88, bits); Set(92, red); Set(104, alpha);
            if (dxgi >= 0) Set(128, dxgi);
            return ($"t{n++:d3}", d);
        }
    }
}
