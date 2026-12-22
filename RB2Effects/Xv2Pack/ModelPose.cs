using System.Numerics;

/// <summary>Where the bones of a model are while an animation plays.</summary>
public sealed class ModelPose
{
    const int Position = 0, Rotation = 1, Size = 2;
    readonly int[] parents;
    readonly Matrix4x4[] bind, fromBind, local, world, skin;
    readonly Dictionary<string, int> bones = [];

    public ModelPose(Skeleton skeleton)
    {
        int count = skeleton.Bones.Count;
        parents = [.. skeleton.Bones.Select(b => b.Parent)];
        bind = [.. skeleton.Bones.Select(b => ToMatrix(b.Matrix))];
        (local, world, skin) = (new Matrix4x4[count], new Matrix4x4[count], new Matrix4x4[count]);
        Array.Fill(world, Matrix4x4.Identity);
        Array.Fill(skin, Matrix4x4.Identity);
        // A bone whose parent does not come before it counts as a root here, but not in Update.
        var place = new Matrix4x4[count];
        for (int i = 0; i < count; i++) place[i] = parents[i] >= 0 && parents[i] < i ? bind[i] * place[parents[i]] : bind[i];
        fromBind = [.. place.Select(p => { Matrix4x4.Invert(p, out Matrix4x4 back); return back; })];
        for (int i = 0; i < count; i++) bones.TryAdd(skeleton.Bones[i].Name, i);
    }

    /// <summary>Per bone, in the space of the model.</summary>
    public IReadOnlyList<Matrix4x4> World => world;
    /// <summary>Per bone, what moves a vertex from its place in the file. Without an animation it does nothing.</summary>
    public IReadOnlyList<Matrix4x4> Skin => skin;

    /// <summary>rest is the skeleton of the animation's file. Its bones are matched to those of the model by name.</summary>
    public void Update(AnimationBank.Animation? motion, Skeleton? rest, float time)
    {
        bind.CopyTo(local, 0);
        foreach (AnimationBank.Track track in motion?.Tracks ?? [])
        {
            if (track.Target is null || !bones.TryGetValue(track.Target, out int bone) || rest?.Bones.Find(b => b.Name == track.Target) is not { } start) continue;
            var (position, turn, size) = Split(start.Matrix);
            // The rest pose of a flat bone cannot be undone, so the animation then replaces the bone's own matrix.
            bool absolute = float.IsNaN(turn.X + turn.Y + turn.Z + turn.W + size.X + size.Y + size.Z);
            if (absolute) (turn, size) = (Quaternion.Identity, new Vector3(Row(0).Length(), Row(1).Length(), Row(2).Length()));
            Vector3 angles = Angles(turn);
            Matrix4x4 now = Matrix4x4.CreateScale(At(Size, size)) * Matrix4x4.CreateFromQuaternion(FromAngles(At(Rotation, angles))) * Matrix4x4.CreateTranslation(At(Position, position));
            if (absolute) { local[bone] = now; continue; }
            Matrix4x4.Invert(Matrix4x4.CreateScale(size) * Matrix4x4.CreateFromQuaternion(turn) * Matrix4x4.CreateTranslation(position), out Matrix4x4 back);
            local[bone] = now * back * bind[bone];

            Vector3 At(int parameter, Vector3 value)
            {
                foreach (AnimationBank.Curve curve in track.Curves) if (curve.Parameter == parameter && curve.Component < 3) value[curve.Component] = curve.At(time);
                return value;
            }
            Vector3 Row(int row) => new(start.Matrix.AsSpan(row * 4, 3));
        }
        for (int i = 0; i < local.Length; i++)
        {
            Matrix4x4 place = Matrix4x4.Identity;
            for (int bone = i, steps = 0; bone >= 0 && bone < local.Length && steps <= local.Length; bone = parents[bone], steps++) place *= local[bone];
            world[i] = place;
            skin[i] = motion is null ? Matrix4x4.Identity : fromBind[i] * place;
        }
    }

    /// <summary>Position, turn and size of a matrix. A mirrored one gets negative sizes.</summary>
    static (Vector3 Position, Quaternion Turn, Vector3 Size) Split(float[] m)
    {
        double[] x = [m[0], m[1], m[2]], y = [m[4], m[5], m[6]], z = [m[8], m[9], m[10]];
        double[] a = Unit(x), b = Unit(Without(y, a)), c = Unit(Without(Without(z, a), b));
        if (a[0] * b[1] * c[2] + b[0] * c[1] * a[2] + c[0] * a[1] * b[2] - c[0] * b[1] * a[2] - b[0] * a[1] * c[2] - a[0] * c[1] * b[2] < 0)
            foreach (double[] axis in new[] { a, b, c }) for (int i = 0; i < 3; i++) axis[i] = -axis[i];

        double[] q;
        if (a[0] + b[1] + c[2] is > 0 and var trace) q = Largest(trace, 3, (b[2] - c[1], 0), (c[0] - a[2], 1), (a[1] - b[0], 2));
        else if (a[0] < b[1] ? b[1] < c[2] : a[0] < c[2]) q = Largest(c[2] - a[0] - b[1], 2, (c[0] + a[2], 0), (c[1] + b[2], 1), (a[1] - b[0], 3));
        else if (a[0] < b[1]) q = Largest(b[1] - c[2] - a[0], 1, (b[0] + a[1], 0), (b[2] + c[1], 2), (c[0] - a[2], 3));
        else q = Largest(a[0] - b[1] - c[2], 0, (a[1] + b[0], 1), (a[2] + c[0], 2), (b[2] - c[1], 3));
        return (new Vector3(m[12], m[13], m[14]) * m[15], new Quaternion((float)q[0], (float)q[1], (float)q[2], (float)q[3]), new Vector3((float)Dot(x, a), (float)Dot(y, b), (float)Dot(z, c)));

        static double[] Largest(double sum, int index, params (double Value, int Index)[] others)
        {
            double root = Math.Sqrt(sum + 1);
            var q = new double[4];
            q[index] = root * 0.5;
            foreach (var (value, i) in others) q[i] = value * (0.5 / root);
            return q;
        }
        static double Dot(double[] v, double[] w) => v[0] * w[0] + v[1] * w[1] + v[2] * w[2];
        static double[] Without(double[] v, double[] axis) { double along = Dot(v, axis); return [v[0] - along * axis[0], v[1] - along * axis[1], v[2] - along * axis[2]]; }
        static double[] Unit(double[] v) { double scale = 1 / Math.Sqrt(Dot(v, v)); return [v[0] * scale, v[1] * scale, v[2] * scale]; }
    }

    static Matrix4x4 ToMatrix(float[] m) => new(m[0], m[1], m[2], m[3], m[4], m[5], m[6], m[7], m[8], m[9], m[10], m[11], m[12], m[13], m[14], m[15]);

    /// <summary>In degrees, turned around X first, then Y, then Z.</summary>
    static Vector3 Angles(Quaternion q)
    {
        const float ToDegrees = 180 / MathF.PI;
        float sine = (q.W * q.Y - q.Z * q.X) * 2;
        double x = Math.Atan2((q.W * q.X + q.Y * q.Z) * 2, 1 - (q.X * q.X + q.Y * q.Y) * 2), z = Math.Atan2((q.X * q.Y + q.W * q.Z) * 2, 1 - (q.Z * q.Z + q.Y * q.Y) * 2);
        double y = MathF.Abs(sine) < 1 ? Math.Asin(sine) : Math.CopySign(Math.PI / 2, sine);
        return new Vector3((float)x * ToDegrees, (float)y * ToDegrees, (float)z * ToDegrees);
    }

    static Quaternion FromAngles(Vector3 degrees)
    {
        (float sx, float cx) = Half(degrees.X);
        (float sy, float cy) = Half(degrees.Y);
        (float sz, float cz) = Half(degrees.Z);
        return new Quaternion(sx * cy * cz - cx * sy * sz, sx * cy * sz + cx * sy * cz, cx * cy * sz - sx * sy * cz, sx * sy * sz + cx * cy * cz);

        static (float Sin, float Cos) Half(float angle)
        {
            double half = (float)(angle * (Math.PI / 180)) * 0.5;
            return ((float)Math.Sin(half), (float)Math.Cos(half));
        }
    }
}

/// <summary>The colours and texture offsets of one material while its animation plays.</summary>
public sealed class MaterialState
{
    const int Colors = 4, Scrolls = 2;

    /// <summary>MatCol0 to MatCol3.</summary>
    public Vector4[] Color { get; } = new Vector4[Colors];
    /// <summary>TexScrl0 and TexScrl1.</summary>
    public Vector4[] Scroll { get; } = new Vector4[Scrolls];

    /// <summary>Curves with parameters 0 to 3 are colours, 4 and 5 offsets. Components are R, G, B, A or U, V.</summary>
    public void Update(MaterialBank.Material material, AnimationBank.Track track, float time)
    {
        for (int i = 0; i < Colors; i++) Color[i] = Read("MatCol" + i, "RGBA", i == 3 ? new Vector4(0, 0, 1, 1) : Vector4.One);
        for (int i = 0; i < Scrolls; i++) Scroll[i] = Read("TexScrl" + i, "UV", default);
        foreach (AnimationBank.Curve curve in track.Curves)
            if (curve.Parameter < Colors) Color[curve.Parameter][curve.Component] = curve.At(time);
            else if (curve.Parameter < Colors + Scrolls) Scroll[curve.Parameter - Colors][curve.Component] = curve.At(time);

        // One value for all components, under the name with or without its number, goes before one value per component.
        Vector4 Read(string name, string components, Vector4 value)
        {
            Dictionary<string, float> from = material.Parameters;
            if (from.TryGetValue(name[..^1], out float all) || from.TryGetValue(name, out all)) return new Vector4(all);
            Vector4 read = default;
            bool found = false;
            for (int i = 0; i < components.Length; i++) if (from.TryGetValue(name + components[i], out float one)) { read[i] = one; found = true; }
            return found ? read : value;
        }
    }
}
