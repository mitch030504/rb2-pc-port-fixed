using System.Numerics;

/// <summary>Where an effect finds bones.</summary>
public interface IBones
{
    Matrix4x4 Base { get; }
    bool TryGet(string bone, out Matrix4x4 matrix);
    /// <summary>The first child of a bone in the script's skeleton that has a name to look for.</summary>
    string? ChildOf(string bone);
}

/// <summary>A place where every bone is in the same spot.</summary>
public sealed class OneBone : IBones
{
    public Matrix4x4 Base { get; set; } = Matrix4x4.Identity;
    public bool TryGet(string bone, out Matrix4x4 matrix) { matrix = Base; return true; }
    public string? ChildOf(string bone) => null;
}

/// <summary>Where the bones of the character are in this frame, as given to xv2fx_step.</summary>
public sealed class BoneSource(EffectScript script) : IBones
{
    public Dictionary<string, Matrix4x4> Bones { get; } = [];
    public Matrix4x4 Base { get; set; } = Matrix4x4.Identity;
    public bool TryGet(string bone, out Matrix4x4 matrix) => Bones.TryGetValue(bone, out matrix);

    public string? ChildOf(string bone)
    {
        int parent = script.Skeleton.FindIndex(b => b.Bone == bone);
        return parent < 0 ? null : script.Skeleton.Find(b => b.Parent == parent).Bone;
    }
}

/// <summary>The bones as one script item sees them: moved, turned and scaled around the item's own bone.</summary>
public sealed class ItemBones(BoneSource source, EffectScript.Item item) : IBones
{
    const float Degree = MathF.PI / 180;

    public string? ChildOf(string bone) => source.ChildOf(bone);
    public Matrix4x4 Base => Moves ? source.Base * Offset : source.Base;

    public bool TryGet(string bone, out Matrix4x4 matrix)
    {
        bool found = source.Bones.TryGetValue(bone, out matrix);
        if (found && Moves) matrix *= Offset;
        return found;
    }

    /// <summary>Where a new effect of this item starts. It stays there unless its parts follow a bone.</summary>
    public Matrix4x4 Start
    {
        get
        {
            var position = Matrix4x4.CreateTranslation(item.Position);
            return ((item.FromBone ?? item.Bone) is { } name && source.Bones.TryGetValue(name, out Matrix4x4 bone) ? bone * position : position) * (Moves ? Offset : Matrix4x4.Identity);
        }
    }

    bool Moves => item.FromBone is not null && item.FromBone != item.Bone || item.Move != default || item.Turn != default || item.Size != 1;

    Matrix4x4 Offset
    {
        get
        {
            Vector3 from = (item.FromBone ?? item.Bone) is { } a && source.Bones.TryGetValue(a, out Matrix4x4 m) ? m.Translation : source.Base.Translation;
            Vector3 to = item.Bone is { } b && source.Bones.TryGetValue(b, out m) ? m.Translation : from;
            Vector3 pivot = from + item.Position;
            Matrix4x4 turn = Matrix4x4.CreateRotationX(item.Turn.X * Degree) * Matrix4x4.CreateRotationY(item.Turn.Y * Degree) * Matrix4x4.CreateRotationZ(item.Turn.Z * Degree);
            return Matrix4x4.CreateTranslation(-pivot) * Matrix4x4.CreateScale(item.Size) * turn * Matrix4x4.CreateTranslation(item.Move + (to - from) + pivot);
        }
    }
}
