using System.Numerics;
using System.Text;

/// <summary>Generated packs with effects that play, named play_*, and the calls used to play them. compare_with_dll.cpp makes the same calls.</summary>
static class EffectSamples
{
    public const int Steps = 150, FirstShot = 24, Count = 48, ModelDraws = 16, TrailDraws = 40, DrawCount = 139;
    const int BsaEntries = 7;
    static readonly string[] Bones = ["b_Head", "b_r_arm2", "b_R_Hand", "b_l_leg2", "b_L_Foot", "b_C_Spine"];

    /// <summary>With draw the pack has programs, textures and richer materials, and its calls are followed by xv2fx_draw.</summary>
    public static (string Name, byte[] Data)[] Pack(int seed, bool draw = false)
    {
        // With their own numbers, drawing 30 gets a trail on which the DLL fails (see "How things are drawn" in FORMAT.md), and
        // 21 a model so flat that the inverse of its matrix is mostly rounding.
        var random = new Random(draw && seed is (21 or 30) ? 1000 + seed : seed);
        return [.. draw ? Look(random, seed) : [],
            ("script.json", Encoding.UTF8.GetBytes(seed < FirstShot ? Script(seed, random) : ShotScript(seed, random))), ("fx/s.bsa", Bsa(random, seed)), ("fx/c.bsa", Bsa(random, seed + 1)), ("fx/a.eepk", Eepk(random, draw, seed < ModelDraws ? 0 : seed < TrailDraws ? 2 : 1)), ("fx/light.ema", Bank(random, 4)), ("fx/LIGHT2.EMA", Bank(random, 4)),
            ("fx/m.emo", ModelSamples.Emo([0x1, 0x2cf, 0x5, 0x203, 0x1, 0x5, 0x1, 0x5], random)), ("fx/m.emm", draw ? Materials(random, seed) : BankSamples.Emm([("mat0", "S", [Number("MatCol0R", 0.5f), Number("MatCol0A", 0.25f), Number("MatCol1", 0.75f), Number("TexScrl1V", 2)]), ("MAT1", "S", [Number("MatCol3G", 4), Number("TexScrl", 3)]), ("mat2", "S", [])])), ("fx/m.ema", Bank(random, 3)), ("fx/m.mat.ema", Bank(random, draw ? 9 : 8)),
            ("fx/p.emb", Archive(("a.emp", Particles(random, seed, draw)), ("B.EMP", Particles(random, seed + 100, draw)), ("c.emp", seed % 4 == 0 ? Damaged(Particles(random, seed + 200, draw)) : Particles(random, seed + 200, draw)))),
            ("fx/t.emb", Archive(("a.etr", Trails(random, seed, draw)), ("B.ETR", Trails(random, seed + 100, draw)))), ("fx/t.emm", draw ? Materials(random, seed) : BankSamples.Emm([("mat0", "S", []), ("mat1", "S", [Number("TexScrl0U", 0.5f), Number("TexScrl0V", -2), Number("TexScrl1U", 3), Number("TexScrl1V", 0.25f)]), ("MAT0", "S", [Number("TexScrl0V", 7)])]))];
        static byte[] Damaged(byte[] file) { file[24 + 37] = 77; return file; } // an unknown type for the first node
        static (string, int, int) Number(string name, float value) => (name, 0, BitConverter.SingleToInt32Bits(value));
    }

    static readonly string[] Shaders = ["S", "SoftParticleA", "T1_VFX_TRC_IX", "missing", "Dist_reFRact", "ScreenRefractA", "X_RI"];

    static IEnumerable<(string, byte[])> Look(Random random, int seed)
    {
        foreach (string name in Shaders) if (name != "missing") foreach (string type in new[] { "vs", "ps" }) yield return ($"program/{name}.{type}", [1, 2]);
        foreach (int i in new[] { 2, 3, 8 }) if (seed % 5 != 0 || i != 8) yield return ($"texture/fx/m.emb|{i}", []);
        yield return ("fx/m.emb", Archive(("a.dds", [])));
    }

    static byte[] Materials(Random random, int seed)
    {
        (string Name, float[] Values)[] flags = [("AlphaBlend", [0, 1, 1, 1.5f]), ("AlphaBlendType", [0, 1, 2, 3]), ("AlphaSortMask", [0, 1]), ("AlphaTest", [0, 100, -5]), ("LowRez", [0, 0, 1, 2]), ("LowRezSmoke", [0, 0, 0, 1]), ("BackFace", [0, 1]), ("TwoSidedRender", [0, 1]), ("ZTestMask", [0, 1]), ("ZWriteMask", [0, 1]), ("Glare", [0, 1, 2])];
        string[] numbers = ["IncidencePower", "IncidenceAlphaBias", "VsFlag0", "VsFlag1", "VsFlag2", "VsFlag3", "MatScale0X", "MatScale0Y", "MatScale0Z", "MatScale0W", "MatScale1X", "MatScale1Y", "MatScale1Z", "MatScale1W", "GlareColR", "GlareColG", "GlareColB", "GlareColA",
            "TexScrl0U", "TexScrl0V", "TexScrl1U", "TexScrl1V", "MatCol0R", "MatCol0G", "MatCol1B", "MatCol1A", "MatCol2R", "MatCol3G", "MatCol3"];
        return BankSamples.Emm([.. new[] { "mat", "m1", "M2", "m3", "m4" }.Select(name => (name, Shaders[random.Next(seed % 2 == 0 ? 4 : Shaders.Length)], ((string, int, int)[])[
            .. flags.Where(_ => random.Next(3) != 0).Select(f => (f.Name, 0, BitConverter.SingleToInt32Bits(f.Values[random.Next(f.Values.Length)]))),
            .. numbers.Where(_ => random.Next(2) == 0).Select(n => (n, 0, BitConverter.SingleToInt32Bits(random.Next(-16, 17) / 8f)))]))]);
    }

    static string Script(int seed, Random random)
    {
        var items = Enumerable.Range(0, 24).Select(i => $$"""
            {"kind":"effect","bit":{{random.Next(4)}},"delay":{{random.Next(20)}},"eepk":"fx/a.eepk","effect":{{random.Next(6)}},"index":{{i}},"frame":{{random.Next(60)}},"speed":{{Pick("1", "1", "0.5", "1.75")}},
             "skip":{{Pick("0", "0", "5")}},"stop":{{Pick("0", "0", "0", "30")}},"off":{{Pick("false", "false", "false", "false", "true")}}{{Pick("", ",\"bone\":\"" + Bone() + "\"")}}{{Pick("", "", ",\"fromBone\":\"" + Bone() + "\"")}},
             "position":{{Vector()}},"move":{{Vector()}},"turn":{{Pick("[0,0,0]", "[0,0,0]", "[30,-45,100]", "[0,180,7.5]")}},"size":{{Pick("1", "1", "1.5")}}}
            """);
        return $$"""{"id2":{{seed * 977}},"entry":{{seed * 31 - 200}},"anchors":[],"skeleton":[["b_C_Spine",-1],["b_Head",0],["b_l_leg2",0],["b_L_Foot",2]],"items":[{{string.Join(",", items)}}]}""";

        string Pick(params string[] from) => from[random.Next(from.Length)];
        string Bone() => random.Next(8) == 0 ? "b_none" : Bones[random.Next(Bones.Length)];
        string Vector() => Pick("[0,0,0]", $"[{random.Next(-9, 9)},{random.Next(-9, 9)}.5,{random.Next(-9, 9)}.25]");
    }

    /// <summary>A script with projectiles, functions and impacts. Every fourth seed pins the projectiles to the target.</summary>
    static string ShotScript(int seed, Random random)
    {
        int id = seed * 977;
        bool impacts = seed % 3 == 0;
        var items = Enumerable.Range(0, 16).Select(i => i switch
        {
            < 9 => $$"""{"kind":"projectile","bit":{{random.Next(4)}},"delay":{{random.Next(20)}},"frame":{{random.Next(60)}},"bac":"{{Convert.ToBase64String(Record())}}"}""",
            < 13 => $$"""{"kind":"function","bit":{{random.Next(4)}},"delay":{{random.Next(30)}},"param":{{random.Next(4)}}}""",
            _ => $$"""{"kind":"{{(impacts ? "impact" : "effect")}}","bit":{{random.Next(4)}},"delay":{{random.Next(30)}},"eepk":"fx/a.eepk","effect":{{random.Next(6)}}}"""
        });
        return $$"""{"id2":{{id}},"entry":{{seed}},"followTarget":{{(seed % 4 == 0 ? "true" : "false")}},"skillEepk":"fx/a.eepk","charaEepk":"fx/a.eepk","commonEepks":{"3":"fx/a.eepk"},"skillBsa":"fx/s.bsa","commonBsa":"fx/c.bsa","anchors":[],"items":[{{string.Join(",", items)}}]}""";

        byte[] Record()
        {
            var w = new ModelSamples.Writer();
            // The bone numbers of b_R_Hand and b_L_Foot, one that is not in the pose and one that does not exist.
            w.U(0, 0, 0, 0, random.Next(9) == 0 ? 1 : id, 0); w.I(random.Next(BsaEntries + 1)); w.U(new[] { 7, 14, 7, 2, 99 }[random.Next(5)]); w.Bytes.AddRange([(byte)random.Next(3), (byte)random.Next(4)]);
            for (int i = 0; i < 6; i++) w.F(random.Next(4) == 0 ? 0 : (random.Next(33) - 16) / (i < 3 ? 4f : 8f));
            w.Bytes.AddRange([(byte)new[] { 0, 3, 5, 6, 7, 9, 3, 1 }[random.Next(8)], 0, 0, 0]);
            w.I(0, 0, 0, 0);
            return [.. w.Bytes];
        }
    }

    /// <summary>Entries that move, carry effects and start each other.</summary>
    static byte[] Bsa(Random random, int seed)
    {
        var w = new ModelSamples.Writer();
        w.Bytes.AddRange("#BSA"u8); w.I(0, 0, 0); w.U(0, BsaEntries); w.I(24); w.I(new int[BsaEntries]);
        for (int e = 0; e < BsaEntries; e++)
        {
            if (e == 5) continue;
            w.Put(24 + e * 4, w.At);
            int[] types = [0, 1, 3, 6], counts = [random.Next(3), random.Next(4), random.Next(2), random.Next(4)];
            int impacts = random.Next(3);
            w.I(0); w.U(impacts, 0, 52, 0, 0, 0); w.I(0); w.U(0, random.Next(30), 0, Entry(), 0, Entry(), 0, types.Length, 52 + impacts * 24, 0); w.I(0, 0, 0);
            for (int i = 0; i < impacts; i++) { w.U(Kind(), random.Next(4) == 0 ? 3 : (seed & ~1) * 977, random.Next(7), 0); w.I(0, 0, 0, 0); }
            int heads = w.At;
            for (int t = 0; t < types.Length; t++) { w.U(types[t], 0, 0, counts[t]); w.I(0, 0); }
            for (int t = 0; t < types.Length; t++)
            {
                int head = heads + t * 16;
                w.Put(head + 8, w.At - head);
                for (int i = 0; i < counts[t]; i++) { int start = random.Next(3) == 0 ? 0 : random.Next(25); w.U(start, start + random.Next(3) * random.Next(15)); }
                w.Put(head + 12, w.At - head);
                for (int i = 0; i < counts[t]; i++)
                    switch (types[t])
                    {
                        case 0: w.U(0, 0, Entry(), 0); w.F(random.Next(5)); w.I(0); break;
                        case 1:
                            w.I(random.Next(5) == 0 ? 2 : random.Next(2) * 0x200000);
                            bool still = random.Next(3) == 0;
                            for (int k = 0; k < 6; k++) w.F(still && k < 3 ? 0 : (random.Next(81) - 40) * (k == 2 ? 6 : 2));
                            for (int k = 0; k < 5; k++) w.I(0);
                            break;
                        case 3: for (int k = 0; k < 16; k++) w.I(0); break;
                        default: w.U(Kind(), random.Next(4) == 0 ? 3 : (seed & ~1) * 977, random.Next(4), 0, random.Next(4) == 0 ? 1 : 0, 0); for (int k = 0; k < 3; k++) w.F(random.Next(9) - 4); break;
                    }
            }
        }
        return [.. w.Bytes];

        int Entry() => random.Next(2) == 0 ? 0xffff : random.Next(BsaEntries + 1);
        int Kind() => new[] { 0, 2, 3, 5, 12, 1 }[random.Next(6)];
    }

    /// <summary>There is one for every kind of part. Each asset also has a file that is missing or of no use.</summary>
    static byte[] Eepk(Random random, bool draw, int mostly)
    {
        var w = new ModelSamples.Writer();
        var names = new List<(int Slot, int From, string Text)>();
        const int Effects = 6;
        (int Type, string[][] Assets)[] containers = [(0, [["m.emo", "m.ema", "m.mat.ema", "m.emm", "m.emb"], ["m.emo", "m.mat.ema", "m.emm", "m.emb"], ["m.ema", "none.emo"], ["m.emo", "none.emb"]]), (3, [["light.ema", "light.ema"], ["m.ema", "LIGHT2.EMA"], ["m.ema"]]), (2, [["A.etr"], ["b.etr"], ["none.etr"]]), (1, [["A.emp"], ["b.emp"], ["c.emp"], ["none.emp"]])];
        w.Bytes.AddRange("#EPK"u8); w.I(0, 7); w.U(containers.Length, Effects); w.I(24, 0);
        int[] at = new int[containers.Length];
        for (int c = 0; c < at.Length; c++) { at[c] = w.At; w.I(0, 0, 0, 0); w.U(containers[c].Type, 0); w.I(0, 0); w.U(0, containers[c].Assets.Length); w.I(0, 0, 0, 0); }
        for (int c = 0; c < at.Length; c++)
        {
            int first = w.At;
            w.Put(at[c] + 32, first - at[c]);
            if (containers[c].Type is 1 or 2) for (int i = 0; i < 3; i++) names.Add((at[c] + 36 + i * 4, at[c], new[] { containers[c].Type == 1 ? "p.emb" : "t.emb", "t.emm", "m.emb" }[i]));
            foreach (string[] files in containers[c].Assets) { w.Bytes.AddRange([0, 0, 0, (byte)files.Length]); w.I(0, 0); }
            for (int a = 0; a < containers[c].Assets.Length; a++)
            {
                int asset = first + a * 12;
                w.Put(asset + 8, w.At - asset);
                foreach (string file in containers[c].Assets[a]) { names.Add((w.At, asset, file)); w.I(0); }
            }
        }
        w.Put(20, w.At);
        int table = w.At;
        w.I(new int[Effects]);
        for (int e = 0; e < Effects; e++)
        {
            w.Put(table + e * 4, w.At);
            int count = 1 + random.Next(4);
            w.U(e, 0, 0, 0, 0, count); w.I(16);
            for (int p = 0, asset = 0, before = -1, start = 0; p < count; p++)
            {
                int part = w.At, type = draw ? mostly != 0 && random.Next(3) != 0 ? mostly : random.Next(mostly == 1 ? 2 : 1) * 2 : random.Next(5) switch { 0 => 0, 1 => 2, 2 => 3, _ => 1 };
                float Small() => random.Next(-40, 40) / 8f;
                // Else the same file again from the same frame.
                if (mostly != 1 || type != before || random.Next(2) == 0) (asset, start) = (random.Next(type switch { 0 => 5, 2 => 3, _ => 4 }), random.Next(12));
                w.U(asset);
                before = type;
                w.Bytes.AddRange([(byte)type, (byte)(random.Next(3) == 0 ? random.Next(4) : 2), (byte)random.Next(5), (byte)random.Next(3), (byte)random.Next(3), 0]);
                w.I(new int[5]); w.U(random.Next(3) == 0 ? random.Next(20) : 0, random.Next(4));
                w.Bytes.AddRange([(byte)(random.Next(256) & (draw ? 0x67 : 0x63)), 0, 0, 0, (byte)(random.Next(3) == 0 ? 1 : 0), 0, (byte)(draw ? random.Next(2) : 0), (byte)(mostly == 1 ? p % 2 : draw ? random.Next(2) : 0)]);
                w.F(Small(), Small(), Small(), Small(), Small(), Small(), Small(), Small(), Small(), Small(), Small(), draw ? random.Next(8) : 0, draw ? random.Next(3) * 8 : 0);
                w.U(start, random.Next(4) switch { 0 => start, 1 => 0, _ => start + 1 + random.Next(12) });
                names.Add((w.At, part, random.Next(9) switch { 0 => "trs", 1 => "b_none", 2 => "", int b => Bones[b % Bones.Length] })); w.I(0);
            }
        }
        foreach (var (slot, from, text) in names) { w.Put(slot, w.At - from); w.Text(text); }
        return [.. w.Bytes];
    }

    static byte[] Archive(params (string Name, byte[] Data)[] files)
    {
        var w = new ModelSamples.Writer();
        w.Bytes.AddRange("#EMB"u8); w.I(0, 0, files.Length, 0, 0, 32, 32 + files.Length * 8); w.I(new int[files.Length * 3]);
        for (int i = 0; i < files.Length; i++) { w.Put(32 + files.Length * 8 + i * 4, w.At); w.Text(files[i].Name); }
        for (int i = 0; i < files.Length; i++) { int at = 32 + i * 8; w.Align(); w.Put(at, w.At - at); w.Put(at + 4, files[i].Data.Length); w.Bytes.AddRange(files[i].Data); }
        return [.. w.Bytes];
    }

    /// <summary>A random .emp with a random tree of up to 8 nodes that live long enough to be seen and do not grow without end.</summary>
    static byte[] Particles(Random random, int seed, bool draw)
    {
        while (true) // some random curves cannot be merged
        {
            byte[] file = ParticleTree(random, seed, draw);
            try { ParticleFile.Read(file); return file; }
            catch (InvalidDataException) { seed += 1000; }
        }
    }

    static byte[] ParticleTree(Random random, int seed, bool draw)
    {
        int count = 3 + random.Next(6);
        (int, int)[] kinds = [.. Enumerable.Range(0, count).Select(i => i == 0 ? (1, random.Next(4)) : random.Next(6) switch { 0 => (0, 0), 1 or 2 => (1, random.Next(4)), _ => (2, draw ? new[] { 0, 1, 2, 3, 4, 5, 5, 5 }[random.Next(8)] : random.Next(6)) })];
        byte[] file = ModelSamples.Emp(seed, seed % 2 == 0, kinds);
        int[] at = new int[count], last = new int[count];
        for (int i = 0, from = 24; i < count; i++) { at[i] = from + file.AsSpan(from).IndexOf(Encoding.ASCII.GetBytes($"node{i}")); from = at[i] + 160; }
        int lastTop = 0;
        for (int i = 0; i < count; i++)
        {
            int parent = i == 0 || random.Next(3) == 0 ? -1 : random.Next(i);
            if (i > 0)
            {
                int before = parent < 0 ? lastTop : last[parent];
                if (parent < 0 || before != 0) I32(at[before] + 152, at[i] - at[before]); else I32(at[parent] + 156, at[i] - at[parent]);
            }
            if (parent < 0) lastTop = i; else last[parent] = i;
            U16(0x26, random.Next(5)); U16(0x28, random.Next(8) == 0 ? 0 : 4 + random.Next(30)); U16(0x2a, random.Next(6));
            file[at[i] + 0x2c] = (byte)(random.Next(2) * random.Next(9)); file[at[i] + 0x2d] = (byte)random.Next(4); file[at[i] + 0x2e] = (byte)(2 + random.Next(7)); file[at[i] + 0x2f] = (byte)random.Next(4);
            U16(0x34, random.Next(4)); U16(0x36, random.Next(3));
            if (kinds[i] is (1, 2 or 3)) { I32(at[i] + 0xc8, random.Next(2)); BitConverter.TryWriteBytes(file.AsSpan(at[i] + 0xcc), random.Next(9) / 16f); }
            if (kinds[i] == (2, 1)) file[at[i] + 0x23] = (byte)random.Next(3);
            if (kinds[i].Item1 == 2)
            {
                // Show one of the four textures; the last two have three frames.
                int textures = BitConverter.ToInt32(file, 20), size = seed % 2 == 0 ? 36 : 28, texture = textures + random.Next(4) * size;
                I32(at[i] + BitConverter.ToInt32(file, at[i] + 0xb4), texture - at[i]);
                for (int t = textures + 2 * size, k = 0; k < 6; k++)
                {
                    int use = t + k / 3 * size, frame = use + 12 + BitConverter.ToInt32(file, use + 24) + k % 3 * (seed % 2 == 0 ? 28 : 20);
                    I32(frame, 1 + (k + seed) % 4); file[use + 2] = (byte)((seed + k / 3) % 3);
                }
            }
            if (draw && kinds[i].Item1 == 2)
            {
                U16(0xb0, random.Next(6)); U16(0x20, (BitConverter.ToUInt16(file, at[i] + 0x20) & (random.Next(6) == 0 ? 0x8fff : 0x87ff)) | random.Next(8) << 12); // two sizes, bit 13 and a second colour
                if (random.Next(2) == 0) I32(at[i] + 0xa4, 0);
                if (kinds[i].Item2 < 2) file[at[i] + 0x23] = (byte)(random.Next(2) * random.Next(4)); // half of them face the camera
                if (kinds[i].Item2 == 5)
                {
                    U16(0x122, random.Next(4));
                    file[at[i] + 0x22] = (byte)(random.Next(4) == 0 ? 0 : random.Next(256));
                    int points = at[i] + BitConverter.ToInt32(file, at[i] + 0x124);
                    if (random.Next(2) == 0) file.AsSpan(points, 8).CopyTo(file.AsSpan(points + 16)); // closed
                }
                if (kinds[i].Item2 == 3) { U16(0x114, random.Next(5)); U16(0x118, random.Next(2)); }
            }
            if (kinds[i] == (2, 3)) { U16(0x110, random.Next(2) * random.Next(30)); U16(0x112, random.Next(4)); }

            void U16(int offset, int value) => BitConverter.TryWriteBytes(file.AsSpan(at[i] + offset), (short)value);
        }
        if (draw) Textures(file, BitConverter.ToInt32(file, 20), 4, seed % 2 == 0 ? 36 : 28, random);
        return file;

        void I32(int offset, int value) => BitConverter.TryWriteBytes(file.AsSpan(offset), value);
    }

    /// <summary>Gives textures a number that exists, and ways to filter and repeat them.</summary>
    static void Textures(byte[] file, int at, int count, int size, Random random)
    {
        for (int i = 0; i < count; i++, at += size)
        {
            file[at + 1] = new byte[] { 2, 3, 8, 255 }[random.Next(8) == 0 ? 3 : random.Next(3)];
            for (int k = 4; k < 8; k++) file[at + k] = (byte)random.Next(3);
        }
    }

    /// <summary>A random .etr with bones that exist and lengths that end within the test.</summary>
    static byte[] Trails(Random random, int seed, bool draw)
    {
        byte[] file = ModelSamples.Etr(seed);
        bool ends = seed % 3 == 0; // no trail in it is endless, so that all of it can start again
        for (int at = 24; at < 24 + 3 * 176; at += 176)
        {
            file.AsSpan(at, 64).Clear();
            if (draw && random.Next(3) == 0) file[at + 0x59] = 0;
            if (draw) for (int from = at + BitConverter.ToInt32(file, at + 0x74), i = 0; i < (file[at + 0x59] + 1) * 4; i++) BitConverter.TryWriteBytes(file.AsSpan(from + i * 4), random.Next(-8, 17) / 16f);
            if (draw) for (int i = 0, table = BitConverter.ToInt32(file, at + 0x70); table != 0 && i < 2; i++) if (BitConverter.ToInt32(file, at + table + i * 4) is not 0 and var texture) Textures(file, at + texture, 1, 0, random);
            Name(0, random.Next(ends ? 3 : 0, 6)); Name(32, random.Next(9));
            U16(0x5a, random.Next(3) * random.Next(12)); U16(0x5e, random.Next(4) switch { 0 => 0, 1 when !ends => -1, _ => random.Next(ends ? 9 : 40) }); U16(0xa0, random.Next(30)); U16(0x6c, random.Next(5));
            file[at + 0x5d] = (byte)(random.Next(3) switch { 0 => 0, 1 => 3, _ => random.Next(60) });
            BitConverter.TryWriteBytes(file.AsSpan(at + 0x60), (draw ? random.Next(2) : 0) | (random.Next(2) * 4) | (random.Next(3) == 0 ? 0x200 : 0) | (random.Next(3) == 0 ? 0x10000 : 0) | (random.Next(4) == 0 ? 0x20000 : 0));

            void U16(int offset, int value) => BitConverter.TryWriteBytes(file.AsSpan(at + offset), (short)value);
            void Name(int offset, int pick) => Encoding.ASCII.GetBytes(pick switch { 0 => "trs", 1 => "b_none", 2 or > 7 => "", _ => Bones[pick % Bones.Length] }).CopyTo(file, at + offset);
        }
        return file;
    }

    /// <summary>An .ema with animations in slots 0, 1 and 3, whose curves use every blend.</summary>
    static byte[] Bank(Random random, int type)
    {
        const int Values = 40, Slots = 4;
        var w = new ModelSamples.Writer();
        w.Bytes.AddRange("#EMA"u8); w.I(0, 37568, 0); w.U(Slots, type == 9 ? 8 : type); w.I(0, 0, 0); w.I(new int[Slots]);
        foreach (int slot in new[] { 0, 1, 3 })
        {
            (int Target, int Parameter, int Component)[] curves = [(0, 2, 0), (0, 2, 1), (0, 2, 2), (0, 2, 3), (0, 3, 0), (0, 3, 1), (0, 3, 2), (0, 1, 0)];
            if (type is 3 or 8 or 9) curves = [.. Enumerable.Range(0, 24).Select(_ => (random.Next(5), random.Next(type == 3 ? 4 : 7), random.Next(4)))];
            curves = [.. curves.Where(_ => random.Next(4) != 0)];
            int start = w.At;
            w.Put(32 + slot * 4, start);
            w.U(0, curves.Length); w.I(Values); w.Bytes.AddRange([4, 5]); w.U(0); w.I(0, 0); w.I(new int[curves.Length]);
            for (int c = 0; c < curves.Length; c++)
            {
                int at = w.At, keys = 1 + random.Next(4), time = random.Next(3);
                w.Put(start + 20 + c * 4, at - start);
                w.U(curves[c].Target); w.Bytes.AddRange([(byte)curves[c].Parameter, (byte)curves[c].Component]); w.U(keys, 0);
                for (int k = 0; k < keys; k++, time += 1 + random.Next(14)) w.Bytes.Add((byte)time);
                w.Align();
                w.Bytes[at + 6] = (byte)(w.At - at);
                for (int k = 0; k < keys; k++) w.U(random.Next(Values - 2) | random.Next(3) << 14);
                w.Align();
            }
            w.Put(start + 16, w.At - start);
            for (int i = 0; i < Values; i++) w.F(random.Next(-64, 64) / 16f);
        }
        if (type is 3 or 8 or 9)
        {
            w.Put(12, w.At);
            if (type == 3) ModelSamples.Skeleton(w, random, "tail", "ROOT", "root", "b_H\u00e9ad"); else ModelSamples.Skeleton(w, random, type == 9 ? ["m1", "", "MAT", "m3"] : ["mat1", "", "MAT0", "none"]);
        }
        return [.. w.Bytes];
    }

    public static IEnumerable<string> Play(Xv2Pack pack, bool draw)
    {
        var run = new EffectRun(pack, 5);
        var renderer = new Renderer(pack);
        for (int t = 0; t < Steps; t++)
        {
            if (t % 9 == 0) run.Event(t / 9 % 4);
            run.Bones.Bones.Clear();
            run.Bones.Base = Matrix4x4.Identity;
            if (t % 10 != 9)
            {
                // The head comes and goes.
                for (int b = t / 25 % 2; b < Bones.Length; b++) run.Bones.Bones[Bones[b]] = Pose(t, b);
                run.Bones.Base = Pose(t, 9);
            }
            run.Step(t % 4 == 3 ? 2 : 1, t % 10 == 9 ? default : new Vector3((t / 6 % 9) - 4, t / 20 % 5, (t / 4 % 7) * 2 - 6));
            yield return run.Info;
            if (draw)
            {
                if (t % 10 != 0) continue;
                renderer.Draw(run, View(t, 7), View(t, 3) with { M14 = 0, M24 = 0, M34 = 0, M44 = 1 }, t % 20 == 0 ? new Vector3(t % 7, 1, -t % 9) : null);
                foreach (string line in Commands(renderer.Commands)) yield return line;
                continue;
            }
            foreach (string line in Shots(run.Projectiles.Projectiles, " ")) yield return line;
            foreach (EffectPart part in run.Effects.Concat(run.Impacts).Concat(run.Projectiles.Effects).SelectMany(e => e.Parts))
            {
                yield return part switch
                {
                    LightPart l => Line("light", l, l.Started ? l.Time : 0, l.Color.X, l.Color.Y, l.Color.Z, l.Color.W, l.Distance.X, l.Distance.Y),
                    ModelPart m => Line("model", m, [m.Started ? m.Time : 0, .. Numbers(m.World)]),
                    TrailPart r => Line("trail", r, r.Time),
                    ParticlePart p => Line("particles", p, [p.Time, .. Numbers(p.World)]),
                    _ => "?"
                };
                if (part is ModelPart { Started: true } model && t % 5 == 0)
                {
                    for (int i = 0; i < model.Pose.World.Count; i++) yield return $"  bone{Text([.. Numbers(model.Pose.World[i]), .. Numbers(model.Pose.Skin[i])])}";
                    foreach (var (name, state) in model.Materials) yield return $"  material{Text([.. state.Color.SelectMany(c => new[] { c.X, c.Y, c.Z, c.W }), .. state.Scroll.SelectMany(c => new[] { c.X, c.Y })])}";
                }
                if (part is ParticlePart particles)
                    foreach (string line in Tree(particles.Root, "  ", t % 5 == 0)) yield return line;
                if (part is TrailPart trail)
                    foreach (TrailPart.Ribbon r in trail.Ribbons)
                    {
                        yield return $"  ribbon {r.Points.Count}{Text([r.LastTime, .. r.Scroll.SelectMany(s => new[] { s?.X ?? 0, s?.Y ?? 0 })])}";
                        if (t % 5 != 0) continue;
                        foreach (TrailPart.Point p in r.Points) yield return $"   {p.Color:x8} {p.SecondColor:x8} {(p.Live ? 1 : 0)}{Text([p.Time, p.End, p.Age, p.Matrix.M11, p.Matrix.M41])}";
                        if (r.Points is [.., var last]) yield return "  " + Text(Numbers(last.Matrix));
                    }
            }
        }

        static Matrix4x4 View(int t, int step)
        {
            var m = new Matrix4x4();
            for (int i = 0; i < 16; i++) m[i / 4, i % 4] = ((i * 5 + t * step) % 13 - 6) / 4f;
            return m;
        }
        static IEnumerable<string> Commands(IReadOnlyList<DrawCommand> commands)
        {
            yield return $"draw {commands.Count}";
            var before = new Dictionary<string, string>();
            foreach (DrawCommand c in commands)
            {
                yield return $" command {c.Program} {string.Join(",", c.Textures)} {string.Join(",", c.Samplers)} {c.Blend} {c.Cull} {(c.DepthTest ? 1 : 0)} {(c.DepthWrite ? 1 : 0)} {(c.Glare ? 1 : 0)} {(c.LowResolution ? 1 : 0)} {string.Join(",", c.Indices)}{Text(Numbers(c.World))}";
                // Only what differs from the command before it.
                for (int i = 0; i < DrawCommand.Slots; i++)
                {
                    if (Changed("vs" + i, c.VertexConstants[i]) is { } a) yield return a;
                    if (Changed("ps" + i, i == 8 ? c.PixelConstants[i]?.Select(v => (float)BitConverter.SingleToInt32Bits(v)) : c.PixelConstants[i]) is { } b) yield return b;
                }
                if (Changed("vertices", c.Vertices) is { } v) yield return v;
            }
            string? Changed(string name, IEnumerable<float>? values)
            {
                string text = values is null ? " none" : Text(values);
                if (before.GetValueOrDefault(name) == text) return null;
                before[name] = text;
                return $"  {name}{text}";
            }
        }
        static IEnumerable<string> Shots(IEnumerable<Projectile> projectiles, string indent)
        {
            foreach (Projectile p in projectiles)
            {
                yield return $"{indent}shot {p.Entry.Slot} {(p.Hit ? 1 : 0)} {p.Life} {p.EffectCount}{Text([p.Age, .. Numbers(p.World), .. Numbers(p.Local)])}";
                foreach (string line in Shots(p.Children, indent + " ")) yield return line;
            }
        }
        static IEnumerable<string> Tree(Particle parent, string indent, bool detail)
        {
            foreach (Particle p in parent.Children)
            {
                yield return $"{indent}{(int)p.Node!.Type}.{p.Node.SubType} {(int)p.State}{Text([p.Age, p.Progress, p.Velocity.X, p.Velocity.Y, p.Velocity.Z])}";
                if (detail)
                {
                    yield return $"{indent}at{Text([.. Numbers(p.Place), .. Numbers(p.Turn), .. Numbers(p.SpawnWorld)])}";
                    if (p.Node.Type == ParticleFile.NodeType.Emission)
                        yield return $"{indent}look {(p.Mirrored ? 1 : 0)} {p.ConeFrames}{Text([p.Spin, p.SpinAxis.X, p.SpinAxis.Y, p.SpinAxis.Z, p.Size.X, p.Size.Y, p.Size.Z, p.Color.X, p.Color.Y, p.Color.Z, p.Color.W, p.SecondColor.X, p.SecondColor.Y, p.SecondColor.Z, p.SecondColor.W, p.Texture?.Frame ?? 0, p.Texture?.Offset.X ?? 0, p.Texture?.Offset.Y ?? 0, p.Texture?.Scale.X ?? 1, p.Texture?.Scale.Y ?? 1])}";
                }
                foreach (string line in Tree(p, indent + " ", detail)) yield return line;
            }
        }
        static string Line(string kind, EffectPart part, params float[] more) =>
            $" {kind} {(part.Started ? 1 : 0)}{(part.Finished ? 1 : 0)}" + Text([part.Scale, .. Numbers(part.Matrix), .. more]);
        static string Text(IEnumerable<float> values) => string.Concat(values.Select(v => FormattableString.Invariant($" {(double)v:F3}")));
        static IEnumerable<float> Numbers(Matrix4x4 m) => Enumerable.Range(0, 16).Select(i => m[i / 4, i % 4]);
        static Matrix4x4 Pose(int t, int bone)
        {
            var m = new Matrix4x4();
            for (int i = 0; i < 16; i++) m[i / 4, i % 4] = i % 4 == 3 ? i / 15 : ((i * 7 + t * 3 + bone * 5) % 11 - 5) / (i < 12 ? 4f : 1f);
            return m;
        }
    }
}
