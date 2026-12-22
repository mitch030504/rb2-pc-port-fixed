using System.Text;
using static Skeleton;

/// <summary>Reader for .etr trail files. Textures and merged curves work as in .emp files.</summary>
public sealed class TrailFile
{
    /// <summary>Source and Unknown are stored in the file, but what they mean is not confirmed.</summary>
    public sealed record Curve(byte Source, byte Unknown, ushort Unknown2, ParticleFile.Curve Values);
    /// <summary>A merged value and the Source of the curve that drives it. Frame times are whole frames, not 0 to 1.</summary>
    public sealed record Animation(AnimatedValue Value, byte Source);
    public sealed record Modifier(byte Kind, byte Unknown, List<Curve> Curves)
    {
        /// <summary>Animations by their first parameter and component.</summary>
        public Dictionary<(int Parameter, int Component), Animation> Values { get; } = [];
    }

    /// <summary>Bone is where the trail grows. With a second bone it lies between the two.</summary>
    public sealed record Trail(string Bone, string SecondBone, byte[] Head)
    {
        /// <summary>Indexes into TrailFile.Textures, or -1.</summary>
        public List<int> Textures { get; } = [];
        public List<float[]> Points { get; } = [];
        /// <summary>Outline across the trail, scaled to stay within 1. The width was multiplied by ShapeScale to make up for it.</summary>
        public List<(float X, float Y)> Shape { get; } = [];
        public float ShapeScale { get; internal set; } = 1;
        public List<Curve> Curves { get; } = [];
        public List<Modifier> Modifiers { get; } = [];
        /// <summary>Animations by the offset of their fixed value: two colours with alpha (0x78 to 0x94) and the width (0x98).</summary>
        public SortedDictionary<int, Animation> Values { get; } = [];
    }

    const int HeadSize = 176, TextureSize = 28;

    public int Version { get; private init; }
    public List<ParticleFile.TextureUse> Textures { get; } = [];
    public List<Trail> Trails { get; } = [];

    public static TrailFile Read(byte[] file)
    {
        if (file.Length < 24 || !file.AsSpan(0, 4).SequenceEqual("#ETR"u8)) throw new InvalidDataException("Not an .etr file.");
        try
        {
            var trails = new TrailFile { Version = I32(file, 8) };
            int trailsAt = I32(file, 16), texturesAt = I32(file, 20);
            for (int i = 0; i < (short)U16(file, 14); i++) trails.Textures.Add(ParticleFile.ReadTexture(file, texturesAt + i * TextureSize, false));
            for (int i = 0; i < (short)U16(file, 12); i++) trails.Trails.Add(ReadTrail(file, trailsAt + i * HeadSize, texturesAt));
            return trails;
        }
        catch (ArgumentOutOfRangeException e) { throw new InvalidDataException("The .etr points outside the file.", e); }
    }

    static Trail ReadTrail(byte[] file, int at, int texturesAt)
    {
        var trail = new Trail(Text(file, at), Text(file, at + 32), file.AsSpan(at, HeadSize).ToArray());
        int table = I32(file, at + 0x70);
        if (table != 0)
            for (int i = 0; i < U16(file, at + 0x6e); i++)
                trail.Textures.Add(I32(file, at + table + i * 4) is not 0 and var offset ? (offset + at - texturesAt) / TextureSize : -1);

        int from = at + I32(file, at + 0x74), edges = I32(file, at + 0x9c);
        for (int i = 0; i <= trail.Head[0x59]; i++, from += 16) trail.Points.Add([F32(file, from), F32(file, from + 4), F32(file, from + 8), F32(file, from + 12)]);
        if (edges > 0)
            for (int i = 0; i < edges + 1; i++, from += 8) trail.Shape.Add((F32(file, from), F32(file, from + 4)));

        ReadCurves(file, at + 0xa8 + I32(file, at + 0xac), U16(file, at + 0xaa), trail.Curves);
        from = at + 0x78 + I32(file, at + 0xa4);
        for (int i = 0; i < U16(file, at + 0xa2); i++, from += 8)
        {
            var modifier = new Modifier(file.AsSpan(from)[0], file.AsSpan(from + 1)[0], []);
            ReadCurves(file, from + I32(file, from + 4), U16(file, from + 2), modifier.Curves);
            (int Parameter, int Component, int Count)[] values = modifier.Kind switch
            {
                >= 2 and <= 5 => [(0, 0, 3), (1, 0, 1)],
                7 => [(1, 0, 3), (2, 0, 1), (2, 1, 1)],
                _ => []
            };
            foreach (var (parameter, component, count) in values)
            {
                Animation animation = modifier.Values[(parameter, component)] = Animate(new float[count], modifier.Curves, parameter, component);
                animation.Value.Frames[0].Values.CopyTo(animation.Value.Fixed, 0);
            }
            trail.Modifiers.Add(modifier);
        }

        Value(0x78, 3, 0, 0);
        Value(0x84, 1, 0, 3);
        Value(0x88, 3, 1, 0);
        Value(0x94, 1, 1, 3);
        Value(0x98, 1, 2, 0);
        FitShape(trail);
        return trail;

        void Value(int offset, int count, int parameter, int component) =>
            trail.Values[offset] = Animate([.. Enumerable.Range(0, count).Select(i => F32(file, at + offset + i * 4))], trail.Curves, parameter, component);
    }

    static Animation Animate(float[] fixedValue, List<Curve> curves, int parameter, int component)
    {
        Curve?[] used = [.. Enumerable.Range(component, fixedValue.Length).Select(c => curves.Find(k => k.Values.Parameter == parameter && k.Values.Component == c))];
        var value = new AnimatedValue(fixedValue);
        value.Animate([.. used.Select(c => c?.Values)], false);
        for (int i = 0; i < value.Frames.Count; i++) value.Frames[i] = (MathF.Round(value.Frames[i].Time * 100), value.Frames[i].Values);
        return new Animation(value, used.FirstOrDefault(c => c is not null)?.Source ?? 0);
    }

    static void FitShape(Trail trail)
    {
        if (trail.Shape.Count == 0) return;
        float scale = trail.Shape.Max(p => Math.Max(Math.Abs(p.X), Math.Abs(p.Y)));
        if (!(scale > 1)) return;
        trail.ShapeScale = scale;
        for (int i = 0; i < trail.Shape.Count; i++) trail.Shape[i] = (trail.Shape[i].X / scale, trail.Shape[i].Y / scale);
        AnimatedValue width = trail.Values[0x98].Value;
        width.Fixed[0] *= scale;
        foreach (var (_, values) in width.Frames) values[0] *= scale;
    }

    static void ReadCurves(byte[] file, int at, int count, List<Curve> curves)
    {
        for (int i = 0; i < count; i++, at += 16)
        {
            ReadOnlySpan<byte> head = file.AsSpan(at, 4);
            int times = at + I32(file, at + 8), values = at + I32(file, at + 12);
            curves.Add(new Curve(head[0], head[3], (ushort)U16(file, at + 4), new ParticleFile.Curve(head[1], head[2] & 15, head[2] >> 4 != 0, 0, 0, 0, 0,
                [.. Enumerable.Range(0, U16(file, at + 6)).Select(k => ((ushort)U16(file, times + k * 2), F32(file, values + k * 4)))])));
        }
    }

    static string Text(byte[] file, int at)
    {
        ReadOnlySpan<byte> rest = file.AsSpan(at);
        int end = rest.IndexOf((byte)0);
        return Encoding.ASCII.GetString(rest[..Math.Min(32, end < 0 ? rest.Length : end)]);
    }
}
