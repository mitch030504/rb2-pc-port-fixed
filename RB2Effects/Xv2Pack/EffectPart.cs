using System.Buffers.Binary;
using System.Numerics;

/// <summary>One playing part of an effect: when it starts and ends, and where it is. Every kind of part builds on this.</summary>
public abstract class EffectPart
{
    /// <summary>Bits of byte 0x20 of the part record. Without FollowBone or FollowPosition the part keeps the place it had at the start.</summary>
    [Flags] enum Follow { Position = 1, Turn = 2, Particles = 4, Aim = 0x20, RandomTurn = 0x40 }
    const byte UseBone = 2;
    protected const byte StopNow = 1, StopAfterLoop = 2;

    readonly EffectList.Part part;
    readonly Matrix4x4 startPosition, startTurn;
    Matrix4x4 start;
    readonly Vector3 position, random, axis;
    readonly bool boneFound;

    /// <summary>axis is the direction of the asset that Follow.Aim points at the next bone, Y by default.</summary>
    protected EffectPart(EffectList.Part part, IBones bones, Matrix4x4 start, int seed, Vector3? axis = null)
    {
        this.axis = axis ?? Vector3.UnitY;
        this.part = part;
        this.start = start;
        Random = new Random(seed);
        position = new Vector3(F32(0x28), F32(0x2c), F32(0x30));
        boneFound = part.Bone != "" && bones.TryGet(part.Bone, out _);
        random = new Vector3((float)Random.NextDouble(), (float)Random.NextDouble(), (float)Random.NextDouble());
        Turn = RandomTurn();
        Matrix4x4 place = !OnBone ? start : boneFound ? BoneMatrix(bones) : Matrix4x4.Identity;
        startPosition = Matrix4x4.CreateTranslation(place.Translation);
        startTurn = WithoutPosition(place);
        Matrix = Matrix4x4.CreateTranslation(position) * place;
        Scale = Between(F32(0x4c), F32(0x50));
    }

    protected Random Random { get; }
    protected int LoopStart => U16(0x5c);
    protected int LoopEnd => U16(0x5e);
    protected bool Loops => (part.Raw[0x24] & 1) != 0;
    protected int AnimationSlot => U16(0x1e);
    /// <summary>Set when the script ended the effect but the part may play on to the end of its loop.</summary>
    protected bool Releasing { get; set; }
    protected virtual bool CanRelease => false;
    protected byte StopMode => part.Raw[5];
    protected Matrix4x4 StartMatrix => start;
    protected string? PartBone => OnBone && !string.IsNullOrWhiteSpace(part.Bone) ? part.Bone : null;
    protected bool FollowsPosition => Has(Follow.Position);
    protected bool ParticlesFollow => Has(Follow.Particles);
    /// <summary>The part stays where the effect started.</summary>
    protected bool Detached => part.Raw[3] == 0 || part.Raw[3] == UseBone && !OnBone;
    protected Matrix4x4 Turn { get; }

    public int Type => part.AssetType;
    public bool Started { get; private set; }
    public bool Finished { get; protected set; }
    /// <summary>Frames it waited, and once started the frames it played.</summary>
    public float Time { get; protected set; }
    public float Scale { get; }
    public Matrix4x4 Matrix { get; private set; }

    /// <summary>Plays one frame.</summary>
    public void Update(IBones bones)
    {
        if (!Started)
        {
            if (Time < U16(0x1c)) { Time++; return; }
            Started = true;
            Time = 0;
        }
        Place(bones);
        Play(bones);
    }

    protected abstract void Play(IBones bones);

    /// <summary>Moves the place where the effect started, for effects that fly along with a projectile.</summary>
    public virtual void MoveTo(Matrix4x4 start, IBones bones) => this.start = start;

    public virtual void Stop()
    {
        if (StopMode == StopNow || StopMode == StopAfterLoop && !CanRelease) Finished = true;
        else if (StopMode == StopAfterLoop) Releasing = true;
    }

    bool OnBone => part.Raw[3] == UseBone && !IsStart(part.Bone);
    /// <summary>Not a bone but the place where the effect started.</summary>
    public const string StartBone = "TRS";
    protected static bool IsStart(string bone) => bone.Equals(StartBone, StringComparison.OrdinalIgnoreCase);
    bool Has(Follow flag) => ((Follow)part.Raw[0x20] & flag) != 0;

    void Place(IBones bones)
    {
        Matrix4x4 now, offset = Matrix4x4.CreateTranslation(position);
        if (boneFound && OnBone && bones.TryGet(part.Bone, out _)) now = BoneMatrix(bones);
        else if (Detached) now = start;
        else return;

        // In every other case the offset is applied after the part is placed, so along the axes of the world.
        if (Has(Follow.Position) && Has(Follow.Turn)) Matrix = offset * now;
        else if (Has(Follow.Position)) Matrix = startTurn * Matrix4x4.CreateTranslation(now.Translation) * offset;
        else if (Has(Follow.Turn)) Matrix = WithoutPosition(now) * startPosition * offset;
        else if (!Detached) Matrix = offset * startTurn * startPosition;
    }

    /// <summary>The part's bone, turned towards the next bone when the part asks for that.</summary>
    Matrix4x4 BoneMatrix(IBones bones)
    {
        if (!bones.TryGet(part.Bone, out Matrix4x4 bone)) return Matrix4x4.Identity;
        if (!Has(Follow.Aim)) return bone;
        string? next = part.Bone.ToLowerInvariant() switch { "b_r_arm2" => "b_R_Hand", "b_l_arm2" => "b_L_Hand", "b_r_leg2" => "b_R_Foot", "b_l_leg2" => "b_L_Foot", _ => null };
        if ((next is null || !bones.TryGet(next, out Matrix4x4 target)) && ((next = bones.ChildOf(part.Bone)) is null || !bones.TryGet(next, out target))) return bone;
        return Aim(bone, target.Translation, Vector3.Normalize(Vector3.TransformNormal(axis, Turn)));
    }

    static Matrix4x4 Aim(Matrix4x4 matrix, Vector3 target, Vector3 axis)
    {
        const float Tiny = 1e-6f, SameDirection = 0.9999f;
        Vector3 to = target - matrix.Translation;
        if (to.LengthSquared() < Tiny) return matrix;
        Matrix4x4 turn = WithoutPosition(matrix), back = Matrix4x4.CreateTranslation(matrix.Translation);
        to = Vector3.Normalize(to);
        Vector3 from = Vector3.Normalize(Vector3.TransformNormal(axis, turn));
        float cos = Math.Clamp(Vector3.Dot(from, to), -1, 1);
        if (cos > SameDirection) return turn * back;
        Vector3 around = Vector3.Cross(from, to);
        if (around.LengthSquared() < Tiny) around = Vector3.Cross(from, Vector3.UnitX);
        if (around.LengthSquared() < Tiny) around = Vector3.Cross(from, Vector3.UnitZ);
        return turn * Matrix4x4.CreateFromQuaternion(Quaternion.CreateFromAxisAngle(Vector3.Normalize(around), (float)Math.Acos(cos))) * back;
    }

    /// <summary>A fixed turn picked between the limits of the part, which are in radians.</summary>
    Matrix4x4 RandomTurn()
    {
        if (!Has(Follow.RandomTurn)) return Matrix4x4.Identity;
        return Matrix4x4.CreateFromQuaternion(Quaternion.CreateFromYawPitchRoll(Pick(0x3c, random.Y), Pick(0x34, random.X), Pick(0x44, random.Z)));

        // The DLL goes through degrees and back, which changes the last digits.
        float Pick(int at, float part)
        {
            float low = (float)(F32(at) * (180 / Math.PI)), high = (float)(F32(at + 4) * (180 / Math.PI));
            return (float)((low + (high - low) * part) * (Math.PI / 180));
        }
    }

    /// <summary>Where the asset is drawn: Matrix with the random turn and the turn that byte 4 asks for.</summary>
    protected Matrix4x4 Facing(IBones bones) => part.Raw[4] switch
    {
        0 => Matrix4x4.CreateRotationY(MathF.PI / 2) * Turn * Matrix4x4.CreateTranslation(Matrix.Translation),
        1 => Turn * (part.Raw[6] switch { 0 => Matrix4x4.CreateRotationY(MathF.PI / 2), 1 => Matrix4x4.CreateRotationX(MathF.PI / 2), _ => Matrix4x4.Identity }
            * (WithoutPosition(bones.Base) * Matrix4x4.CreateTranslation(Matrix.Translation))),
        _ => Turn * Matrix // 3 faces the camera, which is not known yet while stepping
    };

    /// <summary>How visible the part is from here: 0 hidden to 1. Parts can fade with the distance to the camera.</summary>
    protected float Visibility(Vector3 camera)
    {
        const float FadeIn = 2, FadeOut = 20;
        if (!Started) return 0;
        float near = F32(0x54), far = F32(0x58), distance = (camera - Matrix.Translation).Length(), shown;
        if (far <= near) return 1;
        if ((part.Raw[0x26] & 1) == 0)
        {
            if (distance < near || distance >= far) return 0;
            shown = Math.Min((distance - 1) / FadeIn, 1);
        }
        else if (distance > far) shown = (far + FadeOut - distance) * 0.05f;
        else if (distance >= near + FadeIn) return 1;
        else shown = (distance - near) / FadeIn;
        return Math.Max(shown, 0);
    }

    /// <summary>The part stays out of the glow around bright things.</summary>
    protected bool NoGlare => (part.Raw[0x27] & 1) != 0;

    protected float Between(float low, float high) => Math.Abs(low - high) < 1e-5 ? high : (float)Random.NextDouble() * (high - low) + low;
    protected static Matrix4x4 WithoutPosition(Matrix4x4 m) => m * Matrix4x4.CreateTranslation(-m.Translation);
    int U16(int at) => BinaryPrimitives.ReadUInt16LittleEndian(part.Raw.AsSpan(at));
    float F32(int at) => BinaryPrimitives.ReadSingleLittleEndian(part.Raw.AsSpan(at));
}

/// <summary>A light whose colour and range come from an animation.</summary>
public sealed class LightPart(EffectList.Part part, IBones bones, Matrix4x4 start, int seed, AnimationBank bank) : EffectPart(part, bones, start, seed)
{
    const int Colour = 2, Range = 3;
    readonly AnimationBank.Animation? animation = bank.Animations.Find(a => a.Slot == BinaryPrimitives.ReadUInt16LittleEndian(part.Raw.AsSpan(0x1e)));

    public Vector4 Color { get; private set; } = Vector4.One;
    /// <summary>Two distances: inferred to be where the light starts to fade and where it ends.</summary>
    public Vector2 Distance { get; private set; }

    protected override void Play(IBones bones)
    {
        if (animation is null) { Finished = true; return; }
        Time++;
        if (Loops && !Releasing)
        {
            float end = LoopStart == LoopEnd ? animation.Length : LoopEnd;
            if (Time > end) Time = Time + LoopStart - end;
        }
        else if (Time > animation.Length + 1) { Finished = true; return; }
        Vector4 color = Color;
        Vector2 distance = Distance;
        foreach (AnimationBank.Curve curve in animation.Tracks is [var first, ..] ? first.Curves : [])
        {
            float value = curve.At(Time);
            if (curve.Parameter == Colour) color[curve.Component] = value;
            else if (curve.Parameter == Range && curve.Component < 2) distance[curve.Component] = value;
        }
        (Color, Distance) = (color, distance);
    }
}

/// <summary>An animated model.</summary>
public sealed class ModelPart : EffectPart
{
    const int NoAnimation = 1000;
    readonly AnimationBank.Animation? motion, look;
    readonly Skeleton? rest;
    readonly Dictionary<string, MaterialBank.Material> materials;
    readonly Model model;
    readonly string? textureBank;
    readonly int length;
    /// <summary>The time after the last frame. The bones use it, so in the frame that a loop starts again they are one frame late.</summary>
    float shown;

    public ModelPart(EffectList.Part part, IBones bones, Matrix4x4 start, int seed, Model model, AnimationBank? motions, AnimationBank? looks, Dictionary<string, MaterialBank.Material> materials, string? textureBank) : base(part, bones, start, seed)
    {
        motion = motions?.Animations.Find(a => a.Slot == AnimationSlot);
        look = looks?.Animations.Find(a => a.Slot == AnimationSlot);
        length = (motion ?? look)?.Length ?? NoAnimation;
        (Pose, rest, this.materials, this.model, this.textureBank) = (new ModelPose(model.Skeleton), motions?.Skeleton, materials, model, textureBank);
    }

    public Matrix4x4 World { get; private set; } = Matrix4x4.Identity;
    public ModelPose Pose { get; }
    /// <summary>By material name; only those that are animated.</summary>
    public Dictionary<string, MaterialState> Materials { get; } = new(StringComparer.OrdinalIgnoreCase);

    protected override void Play(IBones bones)
    {
        World = Facing(bones);
        if (Loops && !Releasing) { if (Time >= (LoopEnd == 0 ? length : LoopEnd) - 1) Time = LoopStart; }
        else if (Time >= length && !Loops) { Finished = true; return; }
        Pose.Update(motion, rest, shown);
        foreach (AnimationBank.Track track in look?.Tracks ?? [])
        {
            if (track.Target is null || !materials.TryGetValue(track.Target, out MaterialBank.Material? material)) continue;
            if (!Materials.TryGetValue(track.Target, out MaterialState? state)) Materials[track.Target] = state = new MaterialState();
            state.Update(material, track, Time);
        }
        shown = ++Time;
    }

    /// <summary>The pieces to draw. Those without a material or with a broken matrix are left out.</summary>
    public IEnumerable<ModelDraw> Draw(Vector3 camera)
    {
        const int BonesPerPiece = 24;
        float fade = Visibility(camera);
        if (fade == 0) yield break;
        List<Skeleton.Bone> bones = model.Skeleton.Bones;
        Matrix4x4 world = Matrix4x4.CreateScale(Scale) * World;
        foreach (Model.Part part in model.Parts)
        {
            Matrix4x4 at = part.Bone is null ? world : Pose.World[bones.IndexOf(part.Bone)] * world;
            if (!IsFinite(at)) continue;
            foreach (Model.Mesh mesh in part.MeshSets.SelectMany(s => s))
                foreach (Model.Group group in mesh.Groups)
                {
                    if (!materials.TryGetValue(group.Material, out MaterialBank.Material? material)) continue;
                    foreach (Model.Piece piece in group.Pieces)
                    {
                        Matrix4x4[]? skin = mesh.HasWeights ? [.. Enumerable.Range(0, BonesPerPiece).Select(i => i < piece.Bones.Length && piece.Bones[i] < bones.Count ? Pose.Skin[bones.FindIndex(b => b.Name == bones[piece.Bones[i]].Name)] : Matrix4x4.Identity)] : null;
                        if (skin?.All(IsFinite) != false) yield return new ModelDraw(material, Materials.GetValueOrDefault(group.Material), at, skin, mesh, piece, group.Textures, textureBank, fade, NoGlare);
                    }
                }
        }

        static bool IsFinite(Matrix4x4 m) => Enumerable.Range(0, 16).All(i => float.IsFinite(m[i / 4, i % 4]));
    }
}
