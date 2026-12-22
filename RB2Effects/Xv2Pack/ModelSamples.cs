using System.Text;

/// <summary>Generated .ema, .emo, .bsa, .emp and .etr files, good and damaged, used to compare with RB2Effects.dll.</summary>
static class ModelSamples
{
    public static IEnumerable<(string Name, byte[] Data)> All()
    {
        for (int precision = 0; precision < 4; precision++) yield return ($"precision{precision}.ema", Ema(precision, true));
        byte[] ema = Ema(0, true);
        int skeleton = BitConverter.ToInt32(ema, 12);
        yield return ("noskeleton.ema", Ema(0, false));
        yield return ("cut.ema", ema[..^1]);
        yield return ("half.ema", ema[..(ema.Length / 2)]);
        yield return ("tiny.ema", ema[..31]);
        yield return ("magic.ema", Set(ema, 0, 0));
        yield return ("table.ema", Set(ema, 32, 1 << 20));
        yield return ("ik2.ema", Set(ema, skeleton + 2, 1));
        yield return ("bones.ema", Set(ema, skeleton + 8, -100000));
        yield return ("noinverse.ema", Set(ema, skeleton + 28, 0));
        yield return ("nochains.ema", Set(ema, skeleton + 4, 0));
        yield return ("otherchain.ema", Set(ema, skeleton + BitConverter.ToInt32(ema, skeleton + 32), 2));

        for (int seed = 0; seed < 24; seed++) yield return ($"random{seed}.emp", Emp(seed, seed % 2 == 0));
        byte[] emp = Emp(9, true);
        yield return ("half.emp", emp[..(emp.Length / 2)]);
        yield return ("tiny.emp", emp[..23]);
        yield return ("magic.emp", Set(emp, 0, 0));
        yield return ("nonodes.emp", Set(emp, 12, 0));
        yield return ("nodetype.emp", Set(emp, 24 + 36, 0x0300));
        yield return ("emitter.emp", Set(emp, 24 + 36, 0x0104));
        yield return ("emission.emp", Set(emp, 24 + 36, 0x0206));
        yield return ("textures.emp", Set(emp, 20, 1 << 20));

        for (int seed = 0; seed < 24; seed++) yield return ($"random{seed}.etr", Etr(seed));
        byte[] etr = Etr(9);
        yield return ("half.etr", etr[..(etr.Length / 2)]);
        yield return ("tiny.etr", etr[..23]);
        yield return ("magic.etr", Set(etr, 0, 0));
        yield return ("notrails.etr", Set(etr, 12, 0));
        yield return ("trails.etr", Set(etr, 16, 1 << 20));
        yield return ("textures.etr", Set(etr, 20, -8));
        yield return ("edges.etr", Set(etr, 24 + 0x9c, 1 << 20));

        byte[] bsa = Bsa();
        yield return ("good.bsa", bsa);
        yield return ("cut.bsa", bsa[..^1]);
        yield return ("half.bsa", bsa[..(bsa.Length / 2)]);
        yield return ("tiny.bsa", bsa[..23]);
        yield return ("magic.bsa", Set(bsa, 0, 0));
        yield return ("nocount.bsa", Set(bsa, 16, -1));
        yield return ("table.bsa", Set(bsa, 20, 1 << 20));

        int[] formats = [0x1, 0x2cf, 0x82cf, 0x5, 0x8007, 0x203, 0x8203, 0x49];
        byte[] emo = Emo(formats);
        int mesh = emo.AsSpan().IndexOf("#EMG"u8);
        yield return ("good.emo", emo);
        yield return ("cut.emo", emo[..^1]);
        yield return ("half.emo", emo[..(emo.Length / 2)]);
        yield return ("tiny.emo", emo[..31]);
        yield return ("magic.emo", Set(emo, 0, 0));
        yield return ("mesh.emo", Set(emo, mesh, 0));
        yield return ("stride.emo", Set(emo, mesh + BitConverter.ToInt32(emo, mesh + 8), 3));
        yield return ("textures.emo", Set(emo, mesh + BitConverter.ToInt32(emo, mesh + 8) + 4, 0));
        yield return ("vertices.emo", Set(emo, mesh + BitConverter.ToInt32(emo, mesh + 8) + 20, 1 << 20));
    }

    static byte[] Set(byte[] data, int at, int value) { data = [.. data]; BitConverter.TryWriteBytes(data.AsSpan(at), value); return data; }

    /// <summary>Writes i32 slots that are filled in once the offset they hold is known.</summary>
    internal sealed class Writer
    {
        public readonly List<byte> Bytes = [];
        public int At => Bytes.Count;
        public void I(params int[] v) { foreach (int x in v) Bytes.AddRange(BitConverter.GetBytes(x)); }
        public void U(params int[] v) { foreach (int x in v) Bytes.AddRange(BitConverter.GetBytes((ushort)x)); }
        public void F(params float[] v) { foreach (float x in v) Bytes.AddRange(BitConverter.GetBytes(x)); }
        public void Text(string s) { Bytes.AddRange(Encoding.UTF8.GetBytes(s)); Bytes.Add(0); }
        public void Put(int at, int v) { byte[] b = BitConverter.GetBytes(v); for (int i = 0; i < 4; i++) Bytes[at + i] = b[i]; }
        public void Align() { while (At % 4 != 0) Bytes.Add(0); }
    }

    /// <summary>With random the bones have parents, usable matrices, some of them flat.</summary>
    internal static void Skeleton(Writer w, Random? random = null, params string[] names)
    {
        if (names.Length == 0) names = ["root", "b_H\u00e9ad", "", "tail"];
        int start = w.At;
        w.U(names.Length, 0); w.I(2, 0, 0, 0, 0, 0, 0, 0); w.I(new int[6]);
        w.Put(start + 8, w.At - start);
        for (int i = 0; i < names.Length; i++) { bool flat = random?.Next(5) == 0; w.U(random is null ? i : random.Next(5) == 0 ? random.Next(6) : i - 1 - random.Next(i), i + 10, i + 20, i, i + 40, i + 50); w.I(i); w.F(Matrix(i, flat)); }
        w.Put(start + 28, w.At - start);
        for (int i = 0; i < names.Length; i++) w.F([.. Enumerable.Range(0, 16).Select(k => i * 100f + k)]);
        w.Put(start + 32, w.At - start);
        w.U(1, 20); w.Bytes.AddRange([7, 2]); w.U(1, 3, 0); w.F(0.5f, 0.25f); // three bones; the third weight is the next word
        w.U(1, 16); w.Bytes.AddRange([9, 1]); w.U(0, 99, 0); w.F(0.75f);
        w.Put(start + 12, w.At - start);
        int table = w.At; w.I(new int[names.Length]);
        for (int i = 0; i < names.Length; i++) { w.Put(table + i * 4, w.At - start); w.Text(names[i]); }
        w.Align();

        // Rows that happen to lie in one plane are left out: turning them into an angle only gives rounding noise.
        float[] Matrix(int i, bool flat)
        {
            while (true)
            {
                float[] m = [.. Enumerable.Range(0, 16).Select(k => random is null ? k % 5 == 0 ? 1f + i : k * 0.25f : k == 15 ? 1 + i % 2 : k % 4 == 3 || flat && k is > 3 and < 8 ? 0 : random.Next(-8, 9) / 8f)];
                float volume = m[0] * (m[5] * m[10] - m[6] * m[9]) - m[1] * (m[4] * m[10] - m[6] * m[8]) + m[2] * (m[4] * m[9] - m[5] * m[8]);
                if (random is null || flat || Math.Abs(volume) > 0.01f) return m;
            }
        }
    }

    static byte[] Ema(int precision, bool skeleton)
    {
        var w = new Writer();
        w.Bytes.AddRange("#EMA"u8); w.I(0, 37568, 0); w.U(3, 8); w.I(1, 2, 3); w.I(0, 0, 0);
        w.Put(32, w.At); Animation(320, "walk"); w.Put(40, w.At); Animation(3, null);
        if (skeleton) { w.Put(12, w.At); Skeleton(w); }
        return [.. w.Bytes];

        void Animation(int values, string? name)
        {
            int start = w.At;
            w.U(0, 7); w.I(values); w.Bytes.AddRange([4, 5]); w.U(precision); w.I(0, 0); w.I(new int[7]);
            // Target, parameter, flags, then (time, index, blend) per key. Repeats replace the earlier curve.
            Curve(0, 1, 0, 0, (0, 0, 0), (5, 1, 0x40), (9, 2, 0x80), (10, 999, 0));
            Curve(1, 1, 0, 0x02, (0, 255, 0x40), (1, 254, 0x80), (2, 300, 0x40), (3, 300, 0x80), (4, 319, 0x40), (5, 317, 0xc0));
            Curve(2, 3, 2, 0x21, (400, 1, 0x40), (65535, 0, 0));
            Curve(4, 3, 2, 0x72, (400, 1, 0x40), (500, 0, 0x80), (501, 2, 0x40), (502, 1, 0xc1));
            Curve(5, 0, 2, 0x8c, (1, 1, 0));
            Curve(6, 0, 1, 0x00, (77, 0, 0));
            w.Put(start + 16, w.At - start);
            for (int i = 0; i < values; i++) if (precision == 1) w.Bytes.AddRange(BitConverter.GetBytes((Half)(i switch { 0 => -0.0, 1 => 1e-7, 2 => 60000, _ => i * -0.37 }))); else w.F(i * 0.5f - 7);
            w.Align();
            if (name is not null) { w.Put(start + 12, w.At - start - 11); w.Text(name); w.Align(); }

            void Curve(int slot, int target, int parameter, int flags, params (int Time, int Index, int Blend)[] keys)
            {
                w.Put(start + 20 + slot * 4, w.At - start);
                int at = w.At;
                w.U(target); w.Bytes.AddRange([(byte)parameter, (byte)flags]); w.U(keys.Length, 0);
                foreach (var k in keys) if ((flags & 0x20) != 0) w.U(k.Time); else w.Bytes.Add((byte)k.Time);
                w.Align();
                int indexes = w.At - at; w.Bytes[at + 6] = (byte)indexes; w.Bytes[at + 7] = (byte)(indexes >> 8);
                foreach (var k in keys) if ((flags & 0x40) != 0) w.I(k.Index | k.Blend << 24); else w.U(k.Index | (k.Blend & 0xc0) << 8);
                w.Align();
            }
        }
    }

    /// <summary>With kinds the nodes are not linked to each other. Their names are node0, node1 and so on.</summary>
    internal static byte[] Emp(int seed, bool wide, (int Type, int SubType)[]? unlinked = null)
    {
        var w = new Writer();
        var random = new Random(seed);
        w.Bytes.AddRange("#EMP"u8); w.I(6); w.U(wide ? 0x9300 : 37568, 0, 1, 4); w.I(24, 0);
        (int Type, int SubType)[] kinds = unlinked ?? [(0, 0), (1, 0), (1, 1), (1, 2), (1, 3), (2, 0), (2, 1), (2, 1), (2, 2), (2, 3), (2, 4), (2, 5)];
        var texturePointers = new List<(int Slot, int Node, int Index)>();
        int[] at = new int[kinds.Length];
        for (int i = 0; i < kinds.Length; i++) { at[i] = w.At; Node(kinds[i].Type, kinds[i].SubType, i); }
        // Node 1 is the child of node 0, node 3 and 4 are children of node 2, and the rest are siblings.
        if (unlinked is null)
        {
        w.Put(at[0] + 156, at[1] - at[0]); w.Put(at[0] + 152, at[2] - at[0]);
        w.Put(at[2] + 156, at[3] - at[2]); w.Put(at[3] + 152, at[4] - at[3]); w.Put(at[2] + 152, at[5] - at[2]);
        for (int i = 5; i < kinds.Length - 1; i++) w.Put(at[i] + 152, at[i + 1] - at[i]);
        }

        int textures = w.At, size = wide ? 36 : 28;
        w.Put(20, textures);
        foreach (var (slot, node, index) in texturePointers) w.Put(slot, index < 0 ? 0 : textures + index * size - node);
        for (int i = 0; i < 4; i++) { int start = w.At; Floats(size / 4); w.Put(start + 8, random.Next(256) | Math.Min(i, 2) << 16); if (i > 1) { w.Put(start + 20, 3 << 16); w.Put(start + 24, i); } }
        for (int i = 2; i < 4; i++) { w.Put(textures + i * size + 24, w.At - (textures + i * size + 12)); Floats(wide ? 21 : 15); }
        return [.. w.Bytes];

        void Floats(int count) { for (int i = 0; i < count; i++) w.F(random.NextSingle() * 10 - 5); }
        void Node(int type, int subType, int index)
        {
            int start = w.At;
            w.Bytes.AddRange(Encoding.ASCII.GetBytes($"node{index}".PadRight(32, index == 5 ? 'x' : '\0')));
            Floats(32 + (type == 2 ? 40 : 12));
            int flags = random.Next(0x1000) | (index % 2 << 12);
            w.Put(start + 32, flags | random.Next(256) << 16 | (index == 7 ? 0 : 1 + random.Next(2)) << 24);
            w.Put(start + 36, subType | type << 8 | 0x7700 << 16);
            w.Put(start + 152, 0); w.Put(start + 156, 0);
            if (type == 1 && subType > 1) w.Put(start + 200, subType - 2);
            if (type == 2)
            {
                w.Put(start + 176, 3 << 16); w.Put(start + 180, w.At - start);
                foreach (int t in new[] { 1, -1, 3 }) { texturePointers.Add((w.At, start, t)); w.I(0); }
                if (subType == 3) { w.Put(start + 276, 5 | 2 << 16); w.Put(start + 284, w.At - start); Floats(12); }
                if (subType == 5) { w.Put(start + 288, 2 | 1 << 16); w.Put(start + 292, w.At - start); Floats(6); }
            }
            int curves = 14; // every parameter and component, with some left out or repeated
            w.Put(start + 136, curves << 16 | index); w.Put(start + 140, w.At - start - 136);
            Curves(curves, 5);
            byte[] modifiers = unlinked is null ? [4, 9, 11, 3, 12] : [5, 9, 5];
            w.Put(start + 144, modifiers.Length); w.Put(start + 148, w.At - start);
            int heads = w.At;
            foreach (byte kind in modifiers) { w.Bytes.AddRange([kind, 1]); w.U(6); w.I(0); }
            for (int i = 0; i < modifiers.Length; i++) { w.Put(heads + i * 8 + 4, w.At - (heads + i * 8)); Curves(6, 3); }
            if (type == 2 && subType == 4) { w.Put(start + 308, w.At - start); w.Bytes.AddRange("#EMG"u8); Floats(5); }
        }

        void Curves(int count, int parameters)
        {
            int heads = w.At;
            for (int i = 0; i < count; i++)
            {
                w.Bytes.AddRange([(byte)random.Next(parameters), (byte)(random.Next(4) | (random.Next(3) == 0 ? 0 : 0x10)), (byte)(random.Next(3) == 0 ? 1 : 0), 7]);
                Floats(1); w.I(0, 0);
            }
            for (int i = 0; i < count; i++)
            {
                int head = heads + i * 16, keys = random.Next(6), length = random.Next(4) switch { 0 => 0, 1 => 101, 2 => 150, _ => random.Next(1, 40) };
                w.Put(head + 8, length | keys << 16); w.Put(head + 12, w.At - head);
                int time = random.Next(2) * random.Next(20);
                int[] times = [.. Enumerable.Range(0, keys).Select(_ => time += random.Next(5) == 0 ? 0 : random.Next(1, 45))];
                if (random.Next(5) == 0) Array.Reverse(times);
                w.U(times); w.Align(); Floats(keys);
            }
        }
    }

    internal static byte[] Etr(int seed)
    {
        var w = new Writer();
        var random = new Random(seed);
        const int trails = 3;
        w.Bytes.AddRange("#ETR"u8); w.I(6, 0x10000 + seed); w.U(trails, 4); w.I(24, 24 + trails * 176);
        for (int i = 0; i < trails; i++)
        {
            w.Bytes.AddRange(Encoding.ASCII.GetBytes($"trail{i}".PadRight(32, i == 1 ? 'x' : '\0') + $"bone{i}".PadRight(32, '\0')));
            Floats(28);
        }
        int textures = w.At;
        for (int i = 0; i < 4; i++) { int start = w.At; Floats(7); w.Put(start + 8, random.Next(256) | Math.Min(i, 2) << 16); if (i > 1) { w.Put(start + 20, 3 << 16); w.Put(start + 24, i); } }
        for (int i = 2; i < 4; i++) { w.Put(textures + i * 28 + 24, w.At - (textures + i * 28 + 12)); Floats(15); }
        for (int i = 0; i < trails; i++)
        {
            int start = 24 + i * 176, edges = i == 0 ? 0 : 2 + i;
            w.Put(start + 0x58, random.Next(256) | random.Next(5) << 8 | random.Next(65536) << 16);
            w.Put(start + 0x6c, random.Next(65536) | 3 << 16);
            w.Put(start + 0x70, i == 2 ? 0 : w.At - start);
            foreach (int t in seed % 2 == 0 ? new[] { 1, -1, 3 } : [3, 1, -1]) w.I(t < 0 ? 0 : textures + t * 28 - start);
            w.Put(start + 0x74, w.At - start);
            Floats((w.Bytes[start + 0x59] + 1) * 4);
            w.Put(start + 0x9c, edges);
            for (int k = 0; edges > 0 && k <= edges; k++) { w.F((random.NextSingle() - 0.5f) * (i == 1 ? 6 : 1)); w.F(random.NextSingle() - 0.5f); }
            byte[] modifiers = [2, 5, 7, 6];
            w.Put(start + 0xa0, random.Next(65536) | modifiers.Length << 16); w.Put(start + 0xa4, w.At - start - 0x78);
            int heads = w.At;
            foreach (byte kind in modifiers) { w.Bytes.AddRange([kind, 1]); w.U(7); w.I(0); }
            for (int k = 0; k < modifiers.Length; k++) { w.Put(heads + k * 8 + 4, w.At - (heads + k * 8)); Curves(7); }
            w.Put(start + 0xa8, random.Next(65536) | 9 << 16); w.Put(start + 0xac, w.At - start - 0xa8);
            Curves(9);
        }
        return [.. w.Bytes];

        void Floats(int count) { for (int i = 0; i < count; i++) w.F(random.NextSingle() * 10 - 5); }
        void Curves(int count)
        {
            int heads = w.At;
            for (int i = 0; i < count; i++)
            {
                w.Bytes.AddRange([(byte)random.Next(4), (byte)random.Next(3), (byte)(random.Next(4) | (random.Next(3) == 0 ? 0 : 0x10)), 7]);
                w.U(random.Next(200), random.Next(6)); w.I(0, 0);
            }
            for (int i = 0; i < count; i++)
            {
                int head = heads + i * 16, keys = w.Bytes[head + 6], time = random.Next(2) * random.Next(20);
                int[] times = [.. Enumerable.Range(0, keys).Select(_ => time += random.Next(5) == 0 ? 0 : random.Next(1, 45))];
                if (random.Next(5) == 0) Array.Reverse(times);
                w.Put(head + 8, w.At - head); w.U(times); w.Align();
                w.Put(head + 12, w.At - head); Floats(keys);
            }
        }
    }

    static byte[] Bsa()
    {
        var w = new Writer();
        var random = new Random(2);
        w.Bytes.AddRange("#BSA"u8); w.I(0, 0, 0); w.U(1, 3); w.I(24); w.I(0, 0, 0);
        w.Put(24, w.At); Entry([]); // the second slot stays unused
        w.Put(32, w.At); Entry([(0, 2), (1, 2), (2, 2), (3, 2), (4, 2), (5, 1), (6, 2), (7, 2), (8, 2), (9, 1), (10, 2), (11, 1), (12, 2), (13, 2), (14, 2), (15, 1), (2, 1), (7, 0), (8, -1)]);
        return [.. w.Bytes];

        void Noise(int count) { for (int i = 0; i < count; i++) w.Bytes.Add((byte)random.Next(256)); }
        void Entry((int Type, int Count)[] blocks)
        {
            int start = w.At, extras = blocks.Length > 0 ? 2 : 0;
            w.I(77); w.U(extras, extras, 52, 0, 52 + 24 * extras, 0); Noise(18);
            w.U(blocks.Length, 52 + 32 * extras); Noise(14);
            Noise(32 * extras);
            int heads = w.At;
            foreach (var (type, count) in blocks) { w.U(type, 1, 2, count); w.I(0, 0); }
            for (int i = 0; i < blocks.Length; i++)
            {
                int head = heads + i * 16, count = Math.Max(0, blocks[i].Count);
                w.Put(head + 8, w.At - head); Noise(4 * count);
                w.Put(head + 12, w.At - head); Noise(88 * count);
            }
        }
    }

    internal static byte[] Emo(int[] formats, Random? bones = null)
    {
        var w = new Writer();
        var random = new Random(1);
        w.Bytes.AddRange("#EMO"u8); w.I(0, 5, 0, 0, 0, 0, 0);
        w.Put(12, w.At);
        int parts = w.At;
        w.U(5, 0); w.I(0); w.I(new int[5]); // four bones, so the last part keeps its own name
        w.Put(parts + 4, w.At - parts);
        int names = w.At; w.I(new int[5]);
        for (int i = 0; i < 5; i++) { w.Put(names + i * 4, w.At - parts); w.Text("part" + i); }
        w.Align();
        for (int i = 0; i < 5; i++)
        {
            int part = w.At;
            w.Put(parts + 8 + i * 4, part - parts);
            if (i is 1 or 2) { w.I(0); continue; }
            w.I(2, 12, 0); MeshSet(formats[..4]); w.Put(part + 8, w.At - part); MeshSet(formats[4..]);
        }
        w.Put(16, w.At); Skeleton(w, bones);
        return [.. w.Bytes];

        void MeshSet(int[] flags)
        {
            int start = w.At;
            w.Bytes.AddRange("#EMG"u8); w.U(1, flags.Length); w.I(new int[flags.Length]);
            for (int i = 0; i < flags.Length; i++) { w.Put(start + 8 + i * 4, w.At - start); Mesh(flags[i]); }
        }

        void Mesh(int flags)
        {
            bool half = (flags & 0x8000) != 0;
            int start = w.At, three = half ? 8 : 12, two = half ? 4 : 8;
            int stride = ((flags & 1) != 0 ? 12 : 0) + ((flags & 2) != 0 ? three : 0) + ((flags & 4) != 0 ? two : 0) + ((flags & 8) != 0 ? two : 0) + ((flags & 0x80) != 0 ? three : 0) + ((flags & 0x40) != 0 ? 4 : 0) + ((flags & 0x200) != 0 ? 4 + three : 0);
            w.I(flags, 2, 0, 0); w.U(6, stride); w.I(0); w.U(4, 4); w.I(0); w.I(new int[12]);
            w.Put(start + 12, w.At - start);
            int lists = w.At; w.I(0, 0);
            w.Put(lists, w.At - start); w.I(2); w.Bytes.AddRange([1, 2, 0x34, 0x56]); w.F(1, 2); w.Bytes.AddRange([7, 8, 0x9a, 0xbc]); w.F(3, 4);
            w.Put(lists + 4, w.At - start); if (bones is null) w.I(0); else { w.I(1); w.Bytes.AddRange([0, 3, 0x21, 0x12]); w.F(0.5f, -1); }
            w.Put(start + 28, w.At - start);
            int pieces = w.At; w.I(0, 0, 0, 0);
            (string Name, int List)[] kinds = [("MAT", 0), ("mat", 9), ("exactly_thirty_two_characters_ok", 1), ("MAT", 0)];
            if (bones is not null) for (int i = 0; i < 4; i++) kinds[i] = (new[] { "MAT", "m1", "m2", "m3", "M4", "none" }[bones.Next(6)], new[] { 0, 0, 1, 1, 9 }[bones.Next(5)]);
            for (int i = 0; i < 4; i++)
            {
                w.Put(pieces + i * 4, w.At - start);
                w.F(i, 1, 2, 3); w.U(kinds[i].List, 3 + i, 2);
                w.Bytes.AddRange(Encoding.UTF8.GetBytes(kinds[i].Name.PadRight(32, '\0')));
                w.U([.. Enumerable.Range(i, 3 + i)]); w.U(i, 3); w.Align();
            }
            w.Put(start + 20, w.At - start);
            for (int i = 0; i < 6 * stride / 4; i++)
                if (half) w.Bytes.AddRange([(byte)random.Next(256), (byte)random.Next(0x3c), (byte)random.Next(256), (byte)random.Next(0x3c)]);
                else w.F(random.NextSingle());
        }
    }
}
