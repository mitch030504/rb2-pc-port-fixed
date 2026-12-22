using System.Numerics;

/// <summary>How a visible particle looks: where its texture starts and how much of it shows, and the colours of its two sides.</summary>
public readonly record struct ParticleLook(Vector2 Uv, Vector2 UvSize, Vector4 Color, Vector4 SecondColor);

/// <summary>Builds the triangles of particles that are not a mesh.</summary>
public static class ParticleShape
{
    /// <summary>How a line of points becomes a ribbon: an upright wall, flat, flat with one side nearer than the other, or leaning.</summary>
    public enum Ribbon { Wall, Flat, Deep, Upright }
    /// <summary>A step along an extruded cone: how far it reaches to both sides.</summary>
    public readonly record struct ConeStep(Vector3 At, float Left, float Right, float Along);

    const float Least = 1e-4f, Tiny = 1e-6f;

    /// <summary>size is the width of the top, the width of the bottom and the height, all measured from the middle.</summary>
    public static BatchVertex[] Quad(Matrix4x4 place, Vector3 size, ParticleLook look)
    {
        BatchVertex a = Corner(-size.X, size.Z, 0, 0, look.Color), b = Corner(size.X, size.Z, 1, 0, look.Color), c = Corner(-size.Y, -size.Z, 0, 1, look.SecondColor);
        return [a, b, c, c, b, Corner(size.Y, -size.Z, 1, 1, look.SecondColor)];

        BatchVertex Corner(float x, float y, int u, int v, Vector4 color) => new(Vector3.Transform(new Vector3(x, y, 0), place), default, look.Uv + new Vector2(u, v) * look.UvSize, color);
    }

    public static List<BatchVertex> Cone(Matrix4x4 place, IEnumerable<ConeStep> steps, ParticleLook look) => Join(steps.SelectMany(s =>
    {
        float v = s.Along * look.UvSize.Y + look.Uv.Y;
        return new[] { Point(place, s.At + Vector3.UnitX * s.Left, look.Uv.X, v, look.Color), Point(place, s.At - Vector3.UnitX * s.Right, look.Uv.X + look.UvSize.X, v, look.SecondColor) };
    }));

    /// <summary>A ribbon along a line of points. A line that ends where it starts is closed.</summary>
    public static List<BatchVertex> Line(Matrix4x4 place, Vector2[] points, float size, Ribbon kind, ParticleLook look)
    {
        bool closed = points.Length > 2 && (points[0] - points[^1]).LengthSquared() < Least;
        int count = closed ? points.Length - 1 : points.Length;
        closed &= count > 2;
        if (count < 2) return [];
        float half = MathF.Max(Least, size);
        var lengths = new List<float> { 0 };
        for (int i = 0; i < (closed ? count : count - 1); i++) lengths.Add(lengths[^1] + (points[(i + 1) % count] - points[i]).Length());

        var strip = new List<BatchVertex>();
        for (int i = 0; i < count; i++) Add(i, MathF.Abs(lengths[^1]) >= Tiny ? lengths[i] / lengths[^1] : 0);
        if (closed) Add(0, 1);
        return Join(strip);

        void Add(int i, float along)
        {
            Vector2 at = points[i], side = kind == Ribbon.Wall ? default : Side(points.AsSpan(0, count), i, closed, half);
            Vector3 middle = kind is Ribbon.Flat or Ribbon.Deep ? new(at, 0) : new(at.X, 0, at.Y), outward = kind switch
            {
                Ribbon.Flat => new(side, 0),
                Ribbon.Deep => new(side, -size),
                Ribbon.Upright => new(side.X, size * 0.5f, side.Y),
                _ => new(0, half, 0)
            };
            float u = along * look.UvSize.X + look.Uv.X;
            u -= MathF.Floor(u);
            strip.Add(Point(place, middle + outward, u, look.Uv.Y, look.Color));
            strip.Add(Point(place, middle - outward, u, look.Uv.Y + look.UvSize.Y, look.SecondColor));
        }
    }

    /// <summary>From a point of a line to the edge of its ribbon. In a corner that is further, so that the ribbon keeps its width.</summary>
    static Vector2 Side(ReadOnlySpan<Vector2> points, int i, bool closed, float half)
    {
        const float Sharpest = 0.1f, Longest = 4;
        int last = points.Length - 1;
        Vector2 before = Out(points[i] - points[i > 0 ? i - 1 : last]), after = Out(points[i < last ? i + 1 : 0] - points[i]);
        if (!closed && i == 0) return after * half;
        if (!closed && i == last) return before * half;
        Vector2 middle = before + after;
        if (middle.LengthSquared() < Tiny) return after * half;
        middle = Vector2.Normalize(middle);
        float share = Vector2.Dot(middle, after);
        return MathF.Abs(share) < Sharpest ? after * half : middle * Math.Clamp(half / share, -half * Longest, half * Longest);

        static Vector2 Out(Vector2 along)
        {
            if (along.LengthSquared() < Tiny) return Vector2.UnitX;
            along = Vector2.Normalize(along);
            return new Vector2(-along.Y, along.X);
        }
    }

    static BatchVertex Point(Matrix4x4 place, Vector3 at, float u, float v, Vector4 color) => new(Vector3.Transform(at, place), default, new Vector2(u, v), color);

    /// <summary>Nothing is drawn when any point is broken.</summary>
    static List<BatchVertex> Join(IEnumerable<BatchVertex> strip)
    {
        BatchVertex[] points = [.. strip];
        return points.All(p => float.IsFinite(p.Position.X) && float.IsFinite(p.Position.Y) && float.IsFinite(p.Position.Z)) ? TrailShape.Triangles(points, [.. Enumerable.Range(0, points.Length)]) : [];
    }

    /// <summary>Colours have 8 bits per component.</summary>
    public static Vector4 Bytes(Vector4 color)
    {
        for (int i = 0; i < 4; i++) color[i] = Math.Clamp((int)(color[i] * 255), 0, 255) / 255f;
        return color;
    }
}
