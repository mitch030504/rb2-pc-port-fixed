using System.Numerics;

/// <summary>Builds the triangles of a trail from its cross-sections.</summary>
public static class TrailShape
{
    /// <summary>Along runs from 0 at the start of the ribbon to 1 at its end.</summary>
    public readonly record struct Section(Matrix4x4 Matrix, float Width, float Along, float Age, uint Color, uint SecondColor);

    const float Tiny = 1e-6f, Near = 1e-4f;
    static readonly (float X, float Y)[] flat = [(-0.5f, 0), (0.5f, 0)];

    /// <summary>
    /// path has extra width (X + Y), an offset along the third axis (Z) and one along the first (W) for places along the trail. shrink from 0 to 1 pulls everything towards the end of it.
    /// With towards the ribbon turns to face that direction.
    /// </summary>
    public static List<BatchVertex> Build(IReadOnlyList<(float X, float Y)> shape, List<Section> sections, IReadOnlyList<float[]> path, float shrink, int most, Vector3? towards, Vector2 scroll)
    {
        bool byPath = shape.Count == 0 && path.Count > 1;
        if (shape.Count < 2) shape = flat;
        sections = path.Count < 2 ? Thin(sections, most) : Refine(sections, path.Count, most);
        var offsets = new Vector4[sections.Count];
        for (int i = 0; i < offsets.Length; i++)
        {
            Section s = sections[i];
            float along = shrink > 0 ? s.Along + (1 - s.Along) * shrink : s.Along;
            Vector4 o = offsets[i] = At(path, along);
            Matrix4x4 matrix = s.Matrix;
            if (!byPath) matrix.Translation = Axis(matrix, 0) * o.W + Axis(matrix, 2) * (0 - o.Z) + matrix.Translation;
            sections[i] = s with { Matrix = matrix, Width = MathF.Max(Near, s.Width * (o.X + o.Y)), Along = along };
        }

        var turned = towards is { } direction ? Turn(sections, direction) : null;
        int across = shape.Count;
        var points = new BatchVertex[sections.Count * across];
        for (int i = 0; i < sections.Count; i++)
            for (int k = 0; k < across; k++)
            {
                Section s = sections[i];
                Matrix4x4 m = s.Matrix;
                float x = shape[k].X * s.Width, y = shape[k].Y * s.Width;
                Vector3 position;
                if (byPath)
                {
                    float share = Math.Clamp(shape[k].X + 0.5f, 0, 1);
                    position = (Axis(m, 0) * offsets[i].W + Axis(m, 1) * (offsets[i].Z + y) + m.Translation) * share + (1 - share) * (Axis(m, 1) * y + m.Translation);
                }
                else if (turned is null) position = Axis(m, 0) * x + Axis(m, 1) * y + m.Translation;
                else position = m.Translation + turned[i].Side * x + (across == 2 ? default : turned[i].Up * y);
                Vector2 uv = across == 2 ? new(k, i / (float)(sections.Count - 1)) : new(k / (float)(across - 1), i + sections[0].Age);
                points[i * across + k] = new BatchVertex(position, turned?[i].Normal ?? Unit(Axis(m, 2), Vector3.UnitZ), uv + scroll, Color(across == 2 && k == 1 ? s.SecondColor : s.Color));
            }

        // With more than two points across, every pair of sections gives one strip and all strips are joined, which leaves a few stray triangles between them.
        int[] strip = across == 2 ? [.. Enumerable.Range(0, points.Length)]
            : [.. Enumerable.Range(0, sections.Count - 1).SelectMany(i => Enumerable.Range(0, across).SelectMany(k => new[] { i * across + k, (i + 1) * across + k }))];
        return Triangles(points, strip);
    }

    internal static List<BatchVertex> Triangles(BatchVertex[] points, int[] strip)
    {
        var all = new List<BatchVertex>();
        for (int i = 0; i + 2 < strip.Length; i++)
        {
            BatchVertex a = points[strip[i]], b = points[strip[i + 1]], c = points[strip[i + 2]];
            if (a.Position == b.Position || b.Position == c.Position || a.Position == c.Position) continue;
            Vector3 sum = a.Position + b.Position + c.Position;
            if (!float.IsFinite(sum.X + sum.Y + sum.Z)) continue;
            all.AddRange(i % 2 == 0 ? [a, b, c] : [b, a, c]);
        }
        return all;
    }

    /// <summary>Leaves out sections until most + 1 are left, always keeping the last one.</summary>
    static List<Section> Thin(List<Section> sections, int most)
    {
        int count = Math.Max(2, most + 1), last = sections.Count - 1, before = -1;
        if (sections.Count <= count) return sections;
        var kept = new List<Section>();
        for (int i = 0; i < count; i++)
        {
            int at = (int)Math.Round((double)(i * last / (float)(count - 1)));
            if (at == before && before < last) at++;
            kept.Add(sections[before = at]);
        }
        kept[^1] = sections[last];
        return kept;
    }

    /// <summary>Adds a section at every step of the path.</summary>
    static List<Section> Refine(List<Section> sections, int steps, int most)
    {
        float from = MathF.Min(sections[0].Along, sections[^1].Along) - Near, to = MathF.Max(sections[0].Along, sections[^1].Along) + Near;
        List<float> places = [.. sections.Select(s => Math.Clamp(s.Along, 0, 1))];
        places.AddRange(Enumerable.Range(0, steps).Select(i => i / (float)(steps - 1)).Where(p => p >= from && p <= to));
        places.Sort();
        var all = new List<Section>();
        float before = -1;
        foreach (float place in places)
        {
            if (all.Count > 0 && MathF.Abs(place - before) <= Near) continue;
            all.Add(At(sections, before = place));
        }
        return Thin(all, most);
    }

    static Section At(List<Section> sections, float along)
    {
        if (along <= sections[0].Along) return sections[0] with { Along = along };
        int last = sections.Count - 1;
        if (sections[last].Along > along)
            for (int i = 0; i < last; i++)
            {
                Section a = sections[i], b = sections[i + 1];
                if (!(a.Along <= along && along <= b.Along)) continue;
                float length = b.Along - a.Along;
                return (MathF.Abs(length) <= Near ? a : Between(sections[Math.Max(0, i - 1)], a, b, sections[Math.Min(last, i + 2)], (along - a.Along) / length)) with { Along = along };
            }
        return sections[last] with { Along = along };
    }

    /// <summary>A smooth curve through four sections, between the middle two.</summary>
    static Section Between(Section a, Section b, Section c, Section d, float t)
    {
        Matrix4x4 matrix;
        if (Matrix4x4.Decompose(a.Matrix, out Vector3 scaleA, out _, out Vector3 placeA) && Matrix4x4.Decompose(b.Matrix, out Vector3 scaleB, out Quaternion turnB, out Vector3 placeB)
            && Matrix4x4.Decompose(c.Matrix, out Vector3 scaleC, out Quaternion turnC, out Vector3 placeC) && Matrix4x4.Decompose(d.Matrix, out Vector3 scaleD, out _, out Vector3 placeD))
            matrix = Matrix4x4.CreateScale(Curve(scaleA, scaleB, scaleC, scaleD)) * Matrix4x4.CreateFromQuaternion(Quaternion.Slerp(turnB, turnC, t)) * Matrix4x4.CreateTranslation(Curve(placeA, placeB, placeC, placeD));
        else matrix = b.Matrix * (1 - t) + c.Matrix * t;
        return new Section(matrix, Mix(b.Width, c.Width), Mix(b.Along, c.Along), Mix(b.Age, c.Age), MixColor(b.Color, c.Color), MixColor(b.SecondColor, c.SecondColor));

        // Catmull-Rom
        Vector3 Curve(Vector3 a, Vector3 b, Vector3 c, Vector3 d) => (t * (c - a) + b * 2 + t * t * (2 * a - b * 5 + c * 4 - d) + t * t * t * (b * 3 - a - 3 * c + d)) * 0.5f;
        float Mix(float from, float to) => from + (to - from) * t;
        uint MixColor(uint from, uint to)
        {
            uint mixed = 0;
            for (int i = 0; i < 32; i += 8)
            {
                int x = (int)(from >> i & 255), y = (int)(to >> i & 255);
                mixed |= (uint)Math.Clamp((int)((y - x) * Math.Clamp(t, 0, 1) + x), 0, 255) << i;
            }
            return mixed;
        }
    }

    static Vector4 At(IReadOnlyList<float[]> path, float along)
    {
        if (path.Count == 0) return Vector4.UnitX;
        int last = path.Count - 1;
        float at = last * MathF.Max(0, MathF.Min(along, 1));
        int from = (int)MathF.Floor(at);
        Vector4 a = new(path[Math.Max(0, from)]), b = new(path[Math.Min(from + 1, last)]);
        return a + (b - a) * (at - from);
    }

    /// <summary>For a ribbon that faces a direction: which way is across, up and out at every section. A section that does not move takes over from the one before.</summary>
    static (Vector3 Side, Vector3 Up, Vector3 Normal)[] Turn(List<Section> sections, Vector3 direction)
    {
        var all = new (Vector3, Vector3, Vector3)[sections.Count];
        Vector3 facing = Unit(direction, Vector3.UnitZ), along = default, side = default;
        for (int i = 0; i < all.Length; i++)
        {
            Matrix4x4 m = sections[i].Matrix;
            Vector3 way = sections[Math.Min(i + 1, all.Length - 1)].Matrix.Translation - sections[Math.Max(i - 1, 0)].Matrix.Translation;
            if (way.LengthSquared() >= Tiny) along = Vector3.Normalize(way);
            else if (along.LengthSquared() <= Tiny) along = Unit(Axis(m, 1), Vector3.UnitY);

            Vector3 across = Vector3.Cross(along, facing), before = side, rest = side - along * Vector3.Dot(side, along);
            bool turned = before.LengthSquared() > Tiny;
            if (across.LengthSquared() > Near)
            {
                side = Vector3.Normalize(across);
                if (turned && Vector3.Dot(side, before) < 0) side = -side;
            }
            else side = turned && rest.LengthSquared() >= Tiny ? Vector3.Normalize(rest) : Unit(Axis(m, 0), Vector3.UnitX);
            Vector3 up = Vector3.Cross(side, along);
            up = up.LengthSquared() < Tiny ? Unit(Axis(m, 1), Vector3.UnitY) : Vector3.Normalize(up);
            all[i] = (side, up, Unit(up, facing));
        }
        return all;
    }

    static Vector3 Axis(Matrix4x4 m, int row) => new(m[row, 0], m[row, 1], m[row, 2]);
    static Vector3 Unit(Vector3 v, Vector3 otherwise) => v.LengthSquared() < Tiny ? otherwise : Vector3.Normalize(v);
    static Vector4 Color(uint c) => new Vector4(c & 255, c >> 8 & 255, c >> 16 & 255, c >> 24) / 255;
}
