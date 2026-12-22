using Curve = ParticleFile.Curve;

/// <summary>A particle value of one to three components with its curves merged into one table, as the DLL plays it.</summary>
public sealed class AnimatedValue(float[] fixedValue)
{
    const int LoopTableLength = 101;

    /// <summary>Used when nothing is animated.</summary>
    public float[] Fixed { get; } = fixedValue;
    public bool Animated { get; private set; }
    public bool Loops { get; private set; }
    public bool Interpolated { get; private set; } = true;
    /// <summary>Time runs from 0 to 1 over the life of the particle.</summary>
    public List<(float Time, float[] Values)> Frames { get; } = [];

    /// <summary>Time of the last frame, rounded up, or 0 when the value does not change.</summary>
    public int Length => Animated && Frames.Count > 1 ? (int)MathF.Ceiling(Frames.Max(f => f.Time)) : 0;

    /// <summary>The value at a time, in the unit of Frames.</summary>
    public float[] At(float time)
    {
        if (!Animated || Frames.Count == 0) return Fixed;
        int next = Frames.FindIndex(f => f.Time >= time);
        if (next < 0) return Frames[^1].Values;
        var (end, to) = Frames[next];
        if (next == 0 || end == time) return to;
        var (start, from) = Frames[next - 1];
        return Interpolated ? [.. from.Zip(to, (a, b) => (b - a) * ((time - start) / (end - start)) + a)] : from;
    }

    /// <summary>curves has one item per component, null for a component that is not animated.</summary>
    internal void Animate(Curve?[] curves, bool takeDefaults)
    {
        List<(ushort Time, float Value)>?[] sources = [.. curves.Select(c => c is null ? null : Trim(c))];
        Curve? first = curves.FirstOrDefault(c => c is not null);
        (Animated, Interpolated) = (first is not null, first?.Interpolated ?? false);

        List<(ushort Time, float Value)>[] tables = [.. sources.Select((s, i) => new List<(ushort Time, float Value)>())];
        for (int i = 0; i < tables.Length; i++)
        {
            if (sources[i] is not { Count: > 0 } source) { tables[i].Add((0, Fixed[i])); continue; }
            foreach (var key in source)
            {
                int same = tables[i].FindIndex(k => k.Time == key.Time);
                if (same < 0) tables[i].Add(key); else tables[i][same] = key;
            }
        }

        Loops = Animated && curves.All(c => c is null || c.Loop != 0);
        if (!Loops && curves.Any(c => c is { Loop: not 0 })) Repeat(curves, sources, tables);

        // Give every component a key at every time that any of them uses. Filled-in keys count as keys for later times.
        for (int i = 0; i < tables.Length; i++)
            for (int k = 0; k < tables[i].Count; k++)
            {
                ushort time = tables[i][k].Time;
                foreach (var table in tables) if (!table.Exists(t => t.Time == time)) table.Add((time, Sample(table, time, Interpolated)));
            }
        foreach (var table in tables) table.Sort((a, b) => a.Time - b.Time);
        // Happens when a single key of a looping curve already sits on the last frame.
        if (tables.Any(t => t.Count != tables[0].Count)) throw new InvalidDataException("The curves of the .emp cannot be merged.");
        for (int k = 0; k < tables[0].Count; k++) Frames.Add((tables[0][k].Time / 100f, [.. tables.Select(t => t[k].Value)]));
        if (takeDefaults) for (int i = 0; i < Fixed.Length; i++) Fixed[i] = curves[i]?.Default ?? 0;
    }

    // When only some components loop, their keys are written out until the longest component ends.
    static void Repeat(Curve?[] curves, List<(ushort Time, float Value)>?[] sources, List<(ushort Time, float Value)>[] tables)
    {
        int end = Math.Max(LoopTableLength, sources.Max(s => s is null ? 0 : Duration(s)));
        for (int i = 0; i < tables.Length; i++)
        {
            if (curves[i] is not { Loop: not 0 } curve) continue;
            int length = Duration(sources[i]!);
            if (length == 0) { tables[i].Add(((ushort)(end - 1), tables[i][0].Value)); continue; }
            for (int time = length; time < end; time++) tables[i].Add(((ushort)time, Sample(tables[i], time % length, curve.Interpolated)));
        }
    }

    // Cuts the curve at its length and makes sure it has a key on the last frame.
    static List<(ushort Time, float Value)> Trim(Curve curve)
    {
        List<(ushort Time, float Value)> keys = [.. curve.Keys];
        if (curve.Length == 0) return keys;
        int last = curve.Length - 1;
        if (!keys.Exists(k => k.Time == last)) keys.Add(((ushort)last, Sample(keys, last, curve.Interpolated)));
        keys.RemoveAll(k => k.Time > last);
        return keys;
    }

    static int Duration(List<(ushort Time, float Value)> keys) => keys.Count < 2 ? 0 : keys.Max(k => k.Time) + 1;

    static float Sample(List<(ushort Time, float Value)> keys, int time, bool interpolate)
    {
        (ushort Time, float Value)? before = null, after = null;
        foreach (var key in keys)
        {
            if (key.Time == time) return key.Value;
            if (key.Time < time && !(key.Time <= before?.Time)) before = key;
            if (key.Time > time && !(key.Time >= after?.Time)) after = key;
        }
        if (before is not { } a) return after?.Value ?? 0;
        if (after is not { } b || !interpolate) return a.Value;
        return (b.Value - a.Value) * ((time - a.Time) / (float)(b.Time - a.Time)) + a.Value;
    }
}
