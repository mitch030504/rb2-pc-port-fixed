using System.Buffers.Binary;
using System.Numerics;
using System.Text;
using static Skeleton;

/// <summary>Reader for .emo models.</summary>
public sealed class Model
{
    public record struct Vertex(Vector3 Position, Vector3 Normal, Vector3 Tangent, Vector2 Uv, Vector2 Uv2, uint Color, uint Bones, Vector4 Weights);
    /// <summary>Raw keeps the 12 bytes. The DLL splits bytes 2 and 3 into nibbles; bytes 4-11 are two 32-bit values, probably the texture scale.</summary>
    public sealed record TextureUse(byte[] Raw);
    public sealed record Piece(string Material, int TextureList, float[] Center, ushort[] Indices, ushort[] Bones);
    /// <summary>Pieces that share a material name and texture list.</summary>
    public sealed record Group(string Material, int TextureList, TextureUse[] Textures, List<Piece> Pieces);
    public sealed record Mesh(int Flags, Vertex[] Vertices, List<Group> Groups)
    {
        public bool HasSecondUv => (Flags & Uv2) != 0;
        public bool HasColor => (Flags & Color) != 0;
        public bool HasWeights => (Flags & Weights) != 0;
    }
    /// <summary>Bone is set when a skeleton bone points at this part, and the part then takes the bone's name.</summary>
    public sealed class Part { public string Name = ""; public Skeleton.Bone? Bone; public List<List<Mesh>> MeshSets { get; } = []; }

    const int Position = 1, Normal = 2, Uv = 4, Uv2 = 8, Color = 0x40, Tangent = 0x80, Weights = 0x200, HalfFloats = 0x8000;

    public int Version { get; private init; }
    public List<Part> Parts { get; } = [];
    public required Skeleton Skeleton { get; init; }

    public static Model Read(byte[] file)
    {
        if (file.Length < 32 || !file.AsSpan(0, 4).SequenceEqual("#EMO"u8)) throw new InvalidDataException("Not an .emo file.");
        try { return Parse(file); }
        catch (Exception e) when (e is ArgumentOutOfRangeException or OverflowException) { throw new InvalidDataException("The .emo points outside the file.", e); }
    }

    static Model Parse(byte[] file)
    {
        int parts = I32(file, 12), names = parts + I32(file, parts + 4);
        var model = new Model { Version = I32(file, 8), Skeleton = Skeleton.Read(file, I32(file, 16)) };
        for (int i = 0; i < U16(file, parts); i++)
        {
            int at = parts + I32(file, parts + 8 + i * 4);
            var part = new Part { Name = Name(file, parts + I32(file, names + i * 4)) };
            for (int k = 0; k < I32(file, at); k++) part.MeshSets.Add(ReadMeshes(file, at + I32(file, at + 4 + k * 4)));
            model.Parts.Add(part);
        }
        foreach (Skeleton.Bone bone in model.Skeleton.Bones)
            if (bone.MeshIndex < model.Parts.Count) (model.Parts[bone.MeshIndex].Bone, model.Parts[bone.MeshIndex].Name) = (bone, bone.Name);
        return model;
    }

    static List<Mesh> ReadMeshes(byte[] file, int start)
    {
        if (!file.AsSpan(start, 4).SequenceEqual("#EMG"u8)) throw new InvalidDataException("The .emo holds something that is not a mesh.");
        return [.. Enumerable.Range(0, U16(file, start + 6)).Select(i => ReadMesh(file, start + I32(file, start + 8 + i * 4)))];
    }

    static Mesh ReadMesh(byte[] file, int start)
    {
        int lists = start + I32(file, start + 12), pieces = start + I32(file, start + 28);
        var textures = new TextureUse[Math.Max(0, I32(file, start + 4))][];
        for (int i = 0; i < textures.Length; i++)
        {
            int at = start + I32(file, lists + i * 4);
            textures[i] = new TextureUse[checked((uint)I32(file, at))];
            for (int k = 0; k < textures[i].Length; k++) textures[i][k] = new TextureUse(file.AsSpan(at + 4 + k * 12, 12).ToArray());
        }
        var groups = new List<Group>();
        for (int i = 0; i < U16(file, start + 26); i++)
        {
            int at = start + I32(file, pieces + i * 4), indices = U16(file, at + 18), list = U16(file, at + 16);
            var piece = new Piece(FixedName(file, at + 22), list, [.. Enumerable.Range(0, 4).Select(k => F32(file, at + k * 4))],
                Shorts(at + 54, indices), Shorts(at + 54 + indices * 2, U16(file, at + 20)));
            Group? group = groups.Find(g => g.Material == piece.Material && g.TextureList == list);
            if (group is null) groups.Add(group = new Group(piece.Material, list, list < textures.Length ? textures[list] : [], []));
            group.Pieces.Add(piece);
        }
        int flags = I32(file, start);
        return new Mesh(flags, ReadVertices(file, start + I32(file, start + 20), U16(file, start + 16), U16(file, start + 18), flags), groups);

        ushort[] Shorts(int at, int count) => [.. Enumerable.Range(0, count).Select(k => (ushort)U16(file, at + k * 2))];
    }

    // The parts present in a vertex always come in this order. Half-float vectors of three are padded to 8 bytes.
    static Vertex[] ReadVertices(byte[] file, int start, int count, int stride, int flags)
    {
        bool half = (flags & HalfFloats) != 0;
        int three = half ? 8 : 12, two = half ? 4 : 8, used = Size(Position, 12) + Size(Normal, three) + Size(Uv, two) + Size(Uv2, two) + Size(Tangent, three) + Size(Color, 4) + Size(Weights, 4 + three);
        if (count > 0 && used != stride) throw new InvalidDataException("The vertex size does not match the vertex flags.");
        var vertices = new Vertex[count];
        for (int i = 0; i < count; i++)
        {
            int at = start + i * stride;
            ref Vertex v = ref vertices[i];
            v.Color = uint.MaxValue;
            if (Has(Position)) { v.Position = new(F32(file, at), F32(file, at + 4), F32(file, at + 8)); at += 12; }
            if (Has(Normal)) { v.Normal = Three(at); at += three; }
            if (Has(Uv)) { v.Uv = new(One(at, 0), One(at, 1)); at += two; }
            if (Has(Uv2)) { v.Uv2 = new(One(at, 0), One(at, 1)); at += two; }
            if (Has(Tangent)) { v.Tangent = Three(at); at += three; }
            if (Has(Color)) { v.Color = (uint)I32(file, at); at += 4; }
            if (Has(Weights)) { v.Bones = (uint)I32(file, at); Vector3 w = Three(at + 4); v.Weights = new(w, 1 - (w.X + w.Y + w.Z)); }
        }
        return vertices;

        bool Has(int flag) => (flags & flag) != 0;
        int Size(int flag, int size) => Has(flag) ? size : 0;
        float One(int at, int i) => half ? (float)BinaryPrimitives.ReadHalfLittleEndian(file.AsSpan(at + i * 2)) : F32(file, at + i * 4);
        Vector3 Three(int at) => new(One(at, 0), One(at, 1), One(at, 2));
    }

    static string FixedName(byte[] file, int at)
    {
        ReadOnlySpan<byte> name = file.AsSpan(at);
        if (name.IsEmpty) throw new InvalidDataException("A name is outside the file.");
        name = name[..Math.Min(32, name.Length)];
        int end = name.IndexOf((byte)0);
        return Encoding.UTF8.GetString(end < 0 ? name : name[..end]);
    }
}
