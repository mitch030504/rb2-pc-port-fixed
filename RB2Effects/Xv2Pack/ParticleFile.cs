using System.Buffers.Binary;
using System.Text;
using static Skeleton;

/// <summary>Reader for .emp particle files. Fields without a confirmed meaning stay in the raw bytes.</summary>
public sealed class ParticleFile
{
    public enum NodeType { Empty, Emitter, Emission }
    /// <summary>Curve for one component of one parameter. Default is the value outside the curve.</summary>
    public sealed record Curve(byte Parameter, int Component, bool Interpolated, byte Loop, byte Unknown, float Default, ushort Length, (ushort Time, float Value)[] Keys);
    /// <summary>Curves of a modifier, which changes how the particles of a node move.</summary>
    public sealed record Modifier(byte Kind, byte Unknown, List<Curve> Curves)
    {
        /// <summary>Animated values by their first parameter and component.</summary>
        public Dictionary<(int Parameter, int Component), AnimatedValue> Values { get; } = [];
    }
    /// <summary>Texture scrolling: Type 0 is fixed, 1 moves at ScrollU/ScrollV, 2 steps through Frames.</summary>
    public sealed record TextureUse(int Type, float ScrollU, float ScrollV, List<float[]> Frames, byte[] Raw);
    /// <summary>Extra data of an emission: a line shape (points of 2), an extruded cone (points of 4) or an embedded mesh.</summary>
    public sealed record Shape(byte[] Head, List<float[]> Points, byte[]? Mesh);

    public sealed record Node(string Name, NodeType Type, int SubType, byte[] Head, byte[] Data)
    {
        public List<Curve> Curves { get; } = [];
        public List<Modifier> Modifiers { get; } = [];
        public List<Node> Children { get; } = [];
        /// <summary>Emissions only: indexes into ParticleFile.Textures, or -1.</summary>
        public List<int> Textures { get; } = [];
        public Shape? Shape { get; set; }
        /// <summary>Animated values by the offset of their fixed value from the start of the node.</summary>
        public SortedDictionary<int, AnimatedValue> Values { get; } = [];
    }

    const int HeadSize = 160, WideVersion = 0x9300, EmissionSize = 0x110;

    public int Version { get; private init; }
    public List<TextureUse> Textures { get; } = [];
    public List<Node> Nodes { get; } = [];

    byte[] file = [];
    int texturesAt;
    readonly HashSet<int> seen = [];
    bool Wide => Version == WideVersion;
    int TextureSize => Wide ? 36 : 28;

    public static ParticleFile Read(byte[] file)
    {
        if (file.Length < 24 || !file.AsSpan(0, 4).SequenceEqual("#EMP"u8)) throw new InvalidDataException("Not an .emp file.");
        try
        {
            var particles = new ParticleFile { file = file, Version = U16(file, 8), texturesAt = I32(file, 20) };
            for (int i = 0; i < (short)U16(file, 14); i++) particles.Textures.Add(ReadTexture(file, particles.texturesAt + i * particles.TextureSize, particles.Wide));
            if ((short)U16(file, 12) > 0) particles.ReadNodes(I32(file, 16), particles.texturesAt == 0 ? file.Length : particles.texturesAt, particles.Nodes);
            particles.file = [];
            return particles;
        }
        catch (ArgumentOutOfRangeException e) { throw new InvalidDataException("The .emp points outside the file.", e); }
    }

    internal static TextureUse ReadTexture(byte[] file, int at, bool wide)
    {
        int type = (short)U16(file, at + 10);
        var frames = new List<float[]>();
        if (type == 0) frames.Add([BitConverter.Int32BitsToSingle(100), .. Floats(file, at + 12, wide ? 6 : 4)]); // one frame lasting 100
        if (type == 2)
            for (int i = 0, size = wide ? 7 : 5, from = at + 12 + I32(file, at + 24); i < U16(file, at + 22); i++, from += size * 4) frames.Add(Floats(file, from, size));
        return new TextureUse(type, type == 1 ? F32(file, at + 12) : 0, type == 1 ? F32(file, at + 16) : 0, frames, file.AsSpan(at, wide ? 36 : 28).ToArray());
    }

    // Siblings are chained by offset. "end" is where the next block starts, which is the only way to size an embedded mesh.
    void ReadNodes(int at, int end, List<Node> nodes)
    {
        while (true)
        {
            if (!seen.Add(at)) throw new InvalidDataException("The nodes of the .emp form a loop.");
            int next = I32(file, at + 152), child = I32(file, at + 156), first = child != 0 ? child : next;
            Node node = ReadNode(at, first != 0 ? at + first : end);
            nodes.Add(node);
            if (child > 0) ReadNodes(at + child, next != 0 ? at + next : end, node.Children);
            if (next == 0) return;
            at += next;
        }
    }

    Node ReadNode(int at, int end)
    {
        int type = file.AsSpan(at + 37)[0], subType = file.AsSpan(at + 36)[0];
        int size = (type, subType) switch
        {
            (0, _) => 0,
            (1, 0) => 32, (1, 1) => 16, (1, 2 or 3) => 48,
            (2, 0) => 0x80, (2, 1) => 0x70, (2, 2) => 0x90, (2, 3) => 0x80, (2, 4) => 0xa0, (2, 5) => 0x90,
            _ => throw new InvalidDataException($"Unknown .emp node type {type}, sub type {subType}.")
        };
        var node = new Node(NodeName(at), (NodeType)type, subType, Bytes(at, HeadSize), Bytes(at + HeadSize, size));
        if (type == 1 && subType > 1 && I32(file, at + 200) is not (0 or 1)) throw new InvalidDataException("Unknown .emp emitter shape.");

        int curves = at + 136 + I32(file, at + 140), curveCount = U16(file, at + 138), modifiers = at + I32(file, at + 148), modifierCount = U16(file, at + 144);
        for (int i = 0; i < curveCount; i++) node.Curves.Add(ReadCurve(curves + i * 16));
        for (int i = 0; i < modifierCount; i++)
        {
            int from = modifiers + i * 8;
            var modifier = new Modifier(file.AsSpan(from)[0], file.AsSpan(from + 1)[0], []);
            for (int k = 0; k < U16(file, from + 2); k++) modifier.Curves.Add(ReadCurve(from + I32(file, from + 4) + k * 16));
            foreach (var (parameter, component, count) in ModifierValues(modifier.Kind))
                Animate(modifier.Values[(parameter, component)] = new AnimatedValue(new float[count]), modifier.Curves, parameter, component, true);
            node.Modifiers.Add(modifier);
        }
        AddValues(node, at);
        if (type != 2) return node;

        int table = I32(file, at + 180);
        if (table != 0)
            for (int i = 0; i < (short)U16(file, at + 178); i++)
                node.Textures.Add(I32(file, at + table + i * 4) is not 0 and var offset ? (offset + at - texturesAt) / TextureSize : -1);
        if (subType == 3) node.Shape = new Shape(Bytes(at + EmissionSize, 16), Points(at + I32(file, at + 284), (short)U16(file, at + 278) + 1, 4), null);
        if (subType == 5) node.Shape = new Shape(Bytes(at + 288, 16), Points(at + I32(file, at + 292), (short)U16(file, at + 288) + 1, 2), null);
        if (subType == 4)
        {
            int mesh = at + I32(file, at + 308);
            end = Math.Min(end, file.Length);
            if (curveCount > 0 && curves > mesh) end = Math.Min(end, curves);
            if (modifierCount > 0 && modifiers > mesh) end = Math.Min(end, modifiers);
            bool present = mesh >= 0 && mesh + 4 <= file.Length && mesh < end && file.AsSpan(mesh, 4).SequenceEqual("#EMG"u8);
            node.Shape = new Shape(Bytes(at + 304, 16), [], present ? Bytes(mesh, end - mesh) : null);
        }
        return node;
    }

    static (int Parameter, int Component, int Count)[] ModifierValues(byte kind) => kind switch
    {
        >= 4 and <= 8 or 10 or 12 => [(0, 0, 3), (1, 0, 1)],
        9 => [(0, 0, 3), (1, 0, 3), (2, 0, 1), (2, 1, 1)],
        11 => [(0, 0, 1)],
        _ => []
    };

    // Which curve drives which value. The meaning of parameters 2 to 4 depends on the node type.
    void AddValues(Node node, int at)
    {
        Value(0, 0, 0x40, 0x44, 0x48);
        Value(1, 0, 0x60, 0x64, 0x68);
        if (node.Type == NodeType.Emitter)
        {
            Value(2, 0, 0xa0);
            Value(2, 1, 0xa8);
            if (node.SubType != 1) Value(2, 2, 0xb0);
            if (node.SubType > 1) { Value(3, 0, 0xb8); Value(3, 1, 0xc0); }
        }
        if (node.Type != NodeType.Emission) return;
        bool separate = (U16(file, at + 32) & 0x1000) != 0; // width and height each have a curve
        Value(2, separate ? 2 : 0, 0xb8);
        Value(separate ? 2 : -1, 0, 0xc0, 0xc8);
        Value(3, 0, 0xd0, 0xd4, 0xd8);
        Value(3, 3, 0xdc);
        Value(4, 0, 0xf0, 0xf4, 0xf8);
        Value(4, 3, 0xfc);
        if (node.SubType is 1 or 3) node.Values[0x118] = new AnimatedValue([0]); else Value(-1, 0, 0x118);
        if (node.SubType != 3 && (node.SubType != 1 || node.Head[35] != 0)) Animate(node.Values[0x118], node.Curves, 1, 3, false);

        void Value(int parameter, int component, params int[] offsets)
        {
            var value = node.Values[offsets[0]] = new AnimatedValue([.. offsets.Select(o => F32(file, at + o))]);
            if (parameter >= 0) Animate(value, node.Curves, parameter, component, false);
        }
    }

    static void Animate(AnimatedValue value, List<Curve> curves, int parameter, int component, bool takeDefaults) =>
        value.Animate([.. Enumerable.Range(component, value.Fixed.Length).Select(c => curves.Find(k => k.Parameter == parameter && k.Component == c))], takeDefaults);

    Curve ReadCurve(int at)
    {
        ReadOnlySpan<byte> head = file.AsSpan(at, 4);
        int count = U16(file, at + 10), times = at + I32(file, at + 12), values = times + (count + 1 & ~1) * 2;
        return new Curve(head[0], head[1] & 15, head[1] >> 4 != 0, head[2], head[3], F32(file, at + 4), (ushort)U16(file, at + 8),
            [.. Enumerable.Range(0, count).Select(i => ((ushort)U16(file, times + i * 2), F32(file, values + i * 4)))]);
    }

    string NodeName(int at)
    {
        int end = file.AsSpan(at).IndexOf((byte)0);
        return end < 0 ? throw new InvalidDataException("A node name in the .emp has no end.") : Encoding.ASCII.GetString(file, at, Math.Min(32, end));
    }

    byte[] Bytes(int at, int size) => file.AsSpan(at, size).ToArray();
    static float[] Floats(byte[] file, int at, int count) => [.. Enumerable.Range(0, count).Select(i => F32(file, at + i * 4))];
    List<float[]> Points(int at, int count, int size) => [.. Enumerable.Range(0, Math.Max(0, count)).Select(i => Floats(file, at + i * size * 4, size))];
}
