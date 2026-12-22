using System.Buffers.Binary;
using System.Text;

/// <summary>Skeleton block shared by .ema animations and .emo models. Offsets are relative to the block.</summary>
public sealed class Skeleton
{
    /// <summary>
    /// Links holds the six u16 at the start of the record: the parent first and the mesh fourth. Matrix is relative to the parent.
    /// InverseBind is a guess at the second matrix, which nothing here or in the played parts of the DLL uses.
    /// </summary>
    public sealed record Bone(string Name, ushort[] Links, float[] Matrix, float[]? InverseBind) { public int Parent => (short)Links[0]; public int MeshIndex => Links[3]; }
    public sealed record IkChain(int Kind, IReadOnlyList<(string Bone, float Weight)> Bones);

    const int BoneSize = 80, MatrixSize = 64;

    public List<Bone> Bones { get; } = [];
    /// <summary>Empty when any chain has a type other than 1, as the DLL then drops them all.</summary>
    public List<IkChain> Chains { get; } = [];

    internal static Skeleton Read(byte[] file, int start)
    {
        if (U16(file, start + 2) != 0) throw new InvalidDataException("IK2 skeleton data is not supported.");
        var skeleton = new Skeleton();
        int bones = start + I32(file, start + 8), names = start + I32(file, start + 12), inverse = I32(file, start + 28);
        for (int i = 0; i < U16(file, start); i++)
        {
            int at = bones + i * BoneSize;
            ushort[] links = [.. Enumerable.Range(0, 6).Select(k => (ushort)U16(file, at + k * 2))];
            skeleton.Bones.Add(new Bone(Name(file, start + I32(file, names + i * 4)), links, Matrix(at + 16), inverse > 0 ? Matrix(start + inverse + i * MatrixSize) : null));
        }
        for (int i = 0, at = start + I32(file, start + 32); i < I32(file, start + 4); at += U16(file, at + 2), i++)
        {
            if (U16(file, at) != 1) { skeleton.Chains.Clear(); break; }
            int count = file.AsSpan(at + 5, 1)[0] + 1, weights = (at + 6 + count * 2 + 3) & ~3;
            int[] indexes = [.. Enumerable.Range(0, count).Select(k => U16(file, at + 6 + k * 2)).ToArray().TakeWhile(b => b < skeleton.Bones.Count)];
            skeleton.Chains.Add(new IkChain(file.AsSpan(at + 4, 1)[0], [.. indexes.Select((b, k) => (skeleton.Bones[b].Name, F32(file, weights + k * 4)))]));
        }
        return skeleton;

        float[] Matrix(int at) => [.. Enumerable.Range(0, 16).Select(k => F32(file, at + k * 4))];
    }

    internal static int I32(byte[] file, int at) => BinaryPrimitives.ReadInt32LittleEndian(file.AsSpan(at));
    internal static int U16(byte[] file, int at) => BinaryPrimitives.ReadUInt16LittleEndian(file.AsSpan(at));
    internal static float F32(byte[] file, int at) => BinaryPrimitives.ReadSingleLittleEndian(file.AsSpan(at));
    /// <summary>UTF-8 up to a zero byte or the end of the file. Offset 0 means no name.</summary>
    internal static string Name(byte[] file, int at)
    {
        if (at == 0) return "";
        ReadOnlySpan<byte> rest = file.AsSpan(at);
        if (rest.IsEmpty) throw new InvalidDataException("A name is outside the file.");
        int end = rest.IndexOf((byte)0);
        return Encoding.UTF8.GetString(end < 0 ? rest : rest[..end]);
    }
}
