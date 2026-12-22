using System.Buffers.Binary;
using static Skeleton;

/// <summary>Reader for .ema animation banks.</summary>
public sealed class AnimationBank
{
    /// <summary>Blend 0x40 has one tangent and 0x80 has two. Any other value has none.</summary>
    public record struct Key(ushort Time, float Value, byte Blend, float Tangent1, float Tangent2);
    public sealed record Curve(byte Parameter, byte Component, byte Flags, Key[] Keys)
    {
        /// <summary>The value at a time in frames. The DLL works out whole frames and draws a straight line between them.</summary>
        public float At(float time)
        {
            int frame = (int)MathF.Floor(time);
            float value = At(frame);
            return frame == time ? value : (At(frame + 1) - value) * (time - frame) + value;
        }

        float At(int frame)
        {
            if (Keys.Length == 0) return 0;
            int next = Array.FindIndex(Keys, k => k.Time >= frame);
            if (next < 0) return Keys[^1].Value;
            if (next == 0 || Keys[next].Time == frame) return Keys[next].Value;
            (Key a, Key b) = (Keys[next - 1], Keys[next]);
            float part = (float)(frame - a.Time) / (b.Time - a.Time);
            double t = part, s = 1 - t;
            return a.Blend switch
            {
                0x80 => (float)(t * t * t * b.Value + (double)(a.Tangent2 + a.Value) * s * 3 * (t * t) + (double)(a.Tangent1 + a.Value) * (s * s) * 3 * t + a.Value * (s * s * s)),
                0x40 => (float)(b.Value * (t * t) + (double)(a.Tangent1 + a.Value) * (s + s) * t + a.Value * (s * s)),
                _ => part * (b.Value - a.Value) + a.Value
            };
        }
    }
    /// <summary>Curves for one bone or material. Target is null when the file has no skeleton.</summary>
    public sealed record Track(string? Target, List<Curve> Curves);
    public sealed record Animation(int Slot, string? Name, List<Track> Tracks)
    {
        /// <summary>The time of the last key.</summary>
        public int Length => Tracks.SelectMany(t => t.Curves).Max(c => c.Keys is [.., var last] ? (int?)last.Time : 0) ?? 0;
    }

    const int WideTimes = 0x20, WideIndexes = 0x40;

    public int Version { get; private init; }
    /// <summary>3 or 8; the DLL keeps one bank of each for a model.</summary>
    public int Type { get; private init; }
    public Skeleton? Skeleton { get; private init; }
    public List<Animation> Animations { get; } = [];

    public static AnimationBank Read(byte[] file)
    {
        try { return Parse(file); }
        catch (ArgumentOutOfRangeException e) { throw new InvalidDataException("The .ema points outside the file.", e); }
    }

    // The DLL does not check the file's magic either.
    static AnimationBank Parse(byte[] file)
    {
        if (file.Length < 32) throw new InvalidDataException("The .ema is too short.");
        int skeleton = I32(file, 12);
        var bank = new AnimationBank { Version = I32(file, 8), Type = U16(file, 18), Skeleton = skeleton > 0 ? Skeleton.Read(file, skeleton) : null };
        for (int slot = 0; slot < U16(file, 16); slot++)
            if (I32(file, 32 + slot * 4) is not 0 and var at) bank.Animations.Add(ReadAnimation(file, at, slot, bank.Skeleton));
        return bank;
    }

    static Animation ReadAnimation(byte[] file, int start, int slot, Skeleton? skeleton)
    {
        int name = I32(file, start + 12), precision = U16(file, start + 10), first = start + I32(file, start + 16);
        var values = new float[Math.Max(0, I32(file, start + 4))];
        if (values.Length > 0 && precision > 2) throw new InvalidDataException($"Unknown .ema value precision {precision}.");
        for (int i = 0; i < values.Length; i++)
            values[i] = precision == 1 ? (float)BinaryPrimitives.ReadHalfLittleEndian(file.AsSpan(first + i * 2)) : F32(file, first + i * 4);

        var animation = new Animation(slot, name == 0 ? null : Name(file, start + name + 11), []);
        for (int i = 0; i < U16(file, start + 2); i++)
        {
            int offset = I32(file, start + 20 + i * 4);
            if (offset == 0) continue;
            int target = U16(file, start + offset);
            string? bone = target < skeleton?.Bones.Count ? skeleton.Bones[target].Name : null;
            Curve curve = ReadCurve(file, start + offset, values);
            Track? track = animation.Tracks.Find(t => t.Target == bone);
            if (track is null) animation.Tracks.Add(track = new Track(bone, []));
            int same = track.Curves.FindIndex(c => (c.Parameter, c.Component) == (curve.Parameter, curve.Component));
            if (same < 0) track.Curves.Add(curve); else track.Curves[same] = curve;
        }
        return animation;
    }

    static Curve ReadCurve(byte[] file, int start, float[] values)
    {
        byte parameter = file.AsSpan(start + 2)[0], flags = file.AsSpan(start + 3)[0];
        int indexes = start + U16(file, start + 6);
        var keys = new Key[U16(file, start + 4)];
        for (int i = 0; i < keys.Length; i++)
        {
            int time = (flags & WideTimes) != 0 ? U16(file, start + 8 + i * 2) : file.AsSpan(start + 8 + i)[0];
            int index, tangent, blend;
            if ((flags & WideIndexes) != 0)
            {
                uint raw = (uint)I32(file, indexes + i * 4);
                index = (int)(raw & 0xffffff); blend = (int)(raw >> 24); tangent = index + 1;
            }
            else
            {
                int raw = U16(file, indexes + i * 2);
                index = raw & 0x3fff; blend = raw >> 8 & 0xc0; tangent = (byte)(raw + 1); // the DLL keeps only the low byte, so 255 wraps to 0
                if (index >= values.Length) index = 0;
            }
            if (index >= values.Length) throw new InvalidDataException("An .ema key has no value.");
            bool one = blend == 0x40 && tangent < values.Length, two = blend == 0x80 && tangent + 1 < values.Length;
            keys[i] = new Key((ushort)time, values[index], (byte)blend, one || two ? values[tangent] : 0, two ? values[tangent + 1] : 0);
        }
        return new Curve(parameter, (byte)(flags & 3), flags, keys);
    }
}
