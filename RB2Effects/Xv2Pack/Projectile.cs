using System.Buffers.Binary;
using System.Numerics;

/// <summary>What the script's "projectile" and "function" items start: projectiles and the effects they carry.</summary>
public sealed class ProjectileSystem(EffectFiles files, BoneSource actor, OneBone target, int seed)
{
    const int MostEffects = 100, RecordSize = 64;
    const float SameFunction = 0.001f;

    readonly List<Projectile> projectiles = [];
    readonly List<EffectRun.Playing> effects = [];
    readonly HashSet<EffectScript.Item> started = [];
    readonly List<float> functions = [];
    int effectCount = seed;

    public IReadOnlyList<Projectile> Projectiles => projectiles;
    public IReadOnlyList<EffectRun.Playing> Effects => effects;
    internal BoneSource Actor => actor;
    internal OneBone Target => target;
    /// <summary>Set while the script pins projectiles to the target.</summary>
    internal Vector3? PinnedTo { get; set; }

    /// <summary>Starts the .bsa entry that a projectile record names. Every item of the script does that only once.</summary>
    public void Start(EffectScript.Item item)
    {
        if (item.Bac is not { Length: >= RecordSize } raw || !started.Add(item)) return;
        var record = new Projectile.Record(raw);
        if (files.Timeline(record.TimelineKind, record.SkillId)?.Find(record.Entry) is { } entry) projectiles.Add(new Projectile(this, entry, record));
    }

    /// <summary>Lets entries go on that wait for this function number.</summary>
    public void AddFunction(float function) { if (!HasFunction(function)) functions.Add(function); }
    internal bool HasFunction(float function) => functions.Exists(f => Math.Abs(f - function) < SameFunction);

    internal EffectRun.Playing? StartEffect(int kind, int skill, int effect, Matrix4x4 at)
    {
        if (effects.Count >= MostEffects || files.Effects(kind, skill) is not { } library || library.Find(effect) is not { } found) return null;
        var playing = new EffectRun.Playing(null, library, found, actor, at, unchecked(effectCount++ * 0x1eef + 0x11), true);
        effects.Add(playing);
        return playing;
    }

    public void Tick()
    {
        for (int i = projectiles.Count - 1; i >= 0; i--)
            if (projectiles[i].Finished) { projectiles[i].Clear(); projectiles.RemoveAt(i); }
            else projectiles[i].Update();
        foreach (EffectRun.Playing effect in effects) effect.Frame();
        effects.RemoveAll(e => e.Finished);
    }

    /// <summary>Whether a projectile is within a distance of the target or has flown past it.</summary>
    public bool Reaches(Vector3 at, float distance) => projectiles.Exists(p => !p.Hit && (Vector3.Distance(at, p.World.Translation) <= distance || Vector3.Dot(at - p.Origin, at - p.World.Translation) < 0));

    /// <summary>Ends every flying projectile at the target and gives the effects to show there.</summary>
    public List<SkillTimeline.ImpactEffect> HitAll(Vector3 at)
    {
        var show = new List<SkillTimeline.ImpactEffect>();
        foreach (Projectile projectile in projectiles.Where(p => !p.Hit))
        {
            projectile.End(at);
            show.AddRange(projectile.Entry.ImpactEffects);
        }
        return show;
    }
}

/// <summary>One playing entry of a .bsa file. It can start other entries, which move on their own.</summary>
public sealed class Projectile
{
    const int DeepestChild = 16;
    const float FramesPerSecond = 60, Tiny = 1e-5f;

    /// <summary>A projectile entry of a .bac file. Only the fields that the DLL uses have names.</summary>
    public sealed class Record(byte[] raw)
    {
        /// <summary>The bone numbers of a .bac.</summary>
        static readonly string[] Bones =
        [
            "b_C_Base", "b_C_Chest", "b_C_Head", "b_C_Neck1", "b_C_Pelvis", "b_C_Spine1", "b_C_Spine2", "b_R_Hand", "b_L_Hand", "b_R_Elbow", "b_L_Elbow", "b_R_Shoulder", "b_L_Shoulder",
            "b_R_Foot", "b_L_Foot", "b_R_Leg1", "b_L_Leg1", "g_C_Head", "g_C_Pelvis", "g_L_Foot", "g_L_Hand", "g_R_Foot", "g_R_Hand", "g_x_CAM", "g_x_LND"
        ];

        public int SkillId => U16(8);
        public int Entry => BinaryPrimitives.ReadInt32LittleEndian(raw.AsSpan(12));
        public string? Bone => Bones.ElementAtOrDefault(U16(16));
        public bool AtTarget => raw[18] == 1;
        /// <summary>1 and 3 start in the direction of the character instead of the bone.</summary>
        public int Facing => raw[19];
        public Vector3 Position => new(F32(20), F32(24), F32(28));
        /// <summary>In radians.</summary>
        public Vector3 Turn => new(F32(32), F32(36), F32(40));
        public int TimelineKind => raw[44];
        public bool ByCharacter => Facing is 1 or 3;

        int U16(int at) => BinaryPrimitives.ReadUInt16LittleEndian(raw.AsSpan(at));
        float F32(int at) => BinaryPrimitives.ReadSingleLittleEndian(raw.AsSpan(at));
    }

    enum Reason { Script, Expired, Hit = 3, Function = 5 }

    /// <summary>A movement item with the speed it has reached.</summary>
    sealed class Motion(SkillTimeline.Item item)
    {
        const int AlongCharacter = 0x200000, Ignored = 2;
        public readonly int Start = item.Start;
        public readonly bool Used = (item.I32(0) & Ignored) == 0, ByCharacter = (item.I32(0) & AlongCharacter) != 0;
        public readonly bool Moves = Math.Abs(item.F32(4)) >= Tiny || Math.Abs(item.F32(8)) >= Tiny || Math.Abs(item.F32(12)) >= Tiny;
        // Per second, in the order forward, right, up; forward is -Z.
        Vector3 speed = new(item.F32(8), item.F32(12), 0 - item.F32(4));
        readonly Vector3 acceleration = new(item.F32(24), item.F32(28), 0 - item.F32(20));

        /// <summary>How far it goes in some frames. The speed changes afterwards.</summary>
        public Vector3 Move(float frames, Matrix4x4 turn)
        {
            float seconds = frames / FramesPerSecond;
            Vector3 step = Vector3.TransformNormal(speed, turn) * seconds;
            speed += acceleration * seconds;
            return step;
        }
    }

    sealed class Carried(SkillTimeline.Item item, EffectRun.Playing effect, float since)
    {
        public SkillTimeline.Item Item => item;
        public EffectRun.Playing Effect => effect;
        public readonly Matrix4x4 Offset = Matrix4x4.CreateTranslation(EffectOffset(item));
        public float? Placed = since;
    }

    readonly ProjectileSystem system;
    readonly Record? record;
    readonly Projectile? parent;
    readonly int depth, expiry;
    readonly Reason reason;
    readonly IBones bones;
    readonly Matrix4x4 firstTurn, localStart;
    readonly List<Motion> motions;
    readonly HashSet<SkillTimeline.Item> done = [];
    readonly List<Carried> carried = [];
    readonly List<Projectile> children = [];
    readonly Matrix4x4 worldStart;
    Matrix4x4 local, leftFrom;
    int life;
    bool follows, expired;
    readonly bool followedAtStart;
    float? leftAt;

    internal Projectile(ProjectileSystem system, SkillTimeline.Entry entry, Record record) : this(system, entry, record, null, Reason.Script, default) { }

    Projectile(ProjectileSystem system, SkillTimeline.Entry entry, Record? record, Projectile? parent, Reason reason, Matrix4x4 at)
    {
        (this.system, Entry, this.record, this.parent, this.reason, depth) = (system, entry, record, parent, reason, parent is null ? 0 : parent.depth + 1);
        bones = parent?.bones ?? (record is { AtTarget: true } ? system.Target : system.Actor);
        motions = Motions();
        firstTurn = record is null ? Matrix4x4.Identity : CharacterTurn(BonePlace());
        follows = followedAtStart = record is { Facing: < 2 or 3 };
        if (record is not null)
        {
            Matrix4x4 bone = BonePlace();
            at = StartTurn(bone) * Matrix4x4.CreateTranslation(record.Position);
            if (!follows) at *= bone;
        }
        local = localStart = at;
        World = worldStart = follows ? at * Frame() : at;
        expiry = Math.Max(1, entry.Life);
        life = LastFrame();
    }

    public SkillTimeline.Entry Entry { get; }
    internal string Info => FormattableString.Invariant($"bone {record?.Bone ?? "-"} start ({Text(worldStart)}) now ({Text(World)})");
    static string Text(Matrix4x4 at) => FormattableString.Invariant($"{at.M41:0.00} {at.M42:0.00} {at.M43:0.00}");
    public Matrix4x4 World { get; private set; }
    public Matrix4x4 Local => local;
    public float Age { get; private set; }
    public int Life => life;
    public bool Hit { get; private set; }
    public IReadOnlyList<Projectile> Children => children;
    public int EffectCount => carried.Count;
    internal Vector3 Origin => worldStart.Translation;
    internal bool Finished => life <= Age && children.Count == 0 && !Pinned;
    bool Pinned => parent is null && !Hit && system.PinnedTo is not null;

    /// <summary>Plays one frame.</summary>
    internal void Update()
    {
        float before = Age;
        if (Pinned)
        {
            Age++;
            follows = false;
            World = PlaceAt(system.PinnedTo!.Value);
        }
        else if (Hit) { Age++; UpdateChildren(); return; }
        else
        {
            Move(before, before + 1);
            Age++;
            if (follows) World = local * Frame();
        }
        bool pinned = Pinned;
        StartEffects(before, Age);
        StartOnFunction(before, Age);
        if (!pinned && !expired && expiry <= Age) { expired = true; StartChild(Entry.NextOnExpiry, Reason.Expired); }
        for (int i = carried.Count - 1; i >= 0; i--)
        {
            Carried c = carried[i];
            if (c.Effect.Finished) carried.RemoveAt(i);
            else if (c.Placed == Age) c.Placed = null; // it was placed when it started in this frame
            else c.Effect.MoveTo(c.Offset * World);
        }
        UpdateChildren();
    }

    void UpdateChildren()
    {
        for (int i = children.Count - 1; i >= 0; i--)
        {
            children[i].Update();
            if (children[i].Finished) { children[i].Clear(); children.RemoveAt(i); }
        }
    }

    internal void End(Vector3 at)
    {
        Clear();
        (Hit, follows) = (true, false);
        Matrix4x4 world = World;
        world.Translation = at;
        World = world;
        StartChild(Entry.NextOnImpact, Reason.Hit);
        life = (int)Age;
    }

    internal void Clear()
    {
        foreach (Carried c in carried) c.Effect.Stop();
        carried.Clear();
        foreach (Projectile child in children) child.Clear();
        children.Clear();
        done.Clear();
    }

    void StartChild(int entry, Reason why)
    {
        if (entry != -1 && depth < DeepestChild && Timeline.Find(entry) is { } next) children.Add(new Projectile(system, next, null, this, why, World));
    }

    SkillTimeline Timeline => Entry.Timeline;

    void StartEffects(float from, float to)
    {
        const int Stop = 1;
        foreach (SkillTimeline.Item item in Entry.Items.GetValueOrDefault(SkillTimeline.Effect) ?? [])
        {
            bool now = to == 0 || from <= 0 && item.Start == 0 ? item.Start == 0 : from < item.Start && item.Start <= to;
            if (!now || !done.Add(item)) continue;
            if (item.U16(8) == Stop)
            {
                for (Projectile? p = this; p is not null; p = p.parent)
                    foreach (Carried c in p.carried.Where(c => c.Item.Raw.AsSpan(0, 6).SequenceEqual(item.Raw.AsSpan(0, 6))).ToArray()) { c.Effect.Stop(); p.carried.Remove(c); }
                continue;
            }
            if (system.StartEffect(item.U16(0), item.U16(2), item.U16(4), Matrix4x4.CreateTranslation(EffectOffset(item)) * WorldAt(item.Start)) is { } effect) carried.Add(new Carried(item, effect, Age));
        }
    }

    void StartOnFunction(float from, float to)
    {
        foreach (SkillTimeline.Item item in Entry.Items.GetValueOrDefault(SkillTimeline.Next) ?? [])
        {
            ushort length = (ushort)(item.End - item.Start);
            bool now = length == 0 ? from <= item.Start && item.Start <= to : to == 0 ? item.Start == 0 : item.Start <= to && from < item.Start + length;
            if (now && !done.Contains(item) && system.HasFunction(item.F32(8))) { StartChild((short)item.U16(4), Reason.Function); done.Add(item); }
        }
    }

    static Vector3 EffectOffset(SkillTimeline.Item item) => new(item.F32(12), item.F32(16), item.F32(20));

    /// <summary>The last frame in which something happens. An entry that a function started only counts its hits and effects.</summary>
    int LastFrame()
    {
        int last = reason == Reason.Function ? 1 : expiry;
        foreach (var (type, items) in Entry.Items)
            if (type != SkillTimeline.Movement && (reason != Reason.Function || type is SkillTimeline.Hitbox or SkillTimeline.Effect))
                foreach (SkillTimeline.Item item in items) if ((ushort)(item.End - item.Start) is > 0 and var length) last = Math.Max(last, item.Start + length);
        return last < 2 ? expiry : last;
    }

    List<Motion> Motions() => [.. (Entry.Items.GetValueOrDefault(SkillTimeline.Movement) ?? []).OrderBy(i => i.Start).Select(i => new Motion(i))];

    void Move(float from, float to)
    {
        for (float next; from < to; from = next)
        {
            next = NextStart(motions, from, to);
            if (motions.FindLast(m => m.Used && m.Start <= from) is not { } motion) continue;
            if (follows && motion.Moves)
            {
                // From the first real movement on it no longer follows the bone.
                World = leftFrom = local * Frame();
                (leftAt, follows) = (from, false);
            }
            if (follows) MoveLocal(ref local, motion, next - from);
            else { Matrix4x4 world = World; MoveWorld(ref world, motion, next - from); World = world; }
        }
    }

    static float NextStart(List<Motion> motions, float from, float to) => motions.Where(m => m.Used && m.Start > from && m.Start < to).Select(m => (float)m.Start).DefaultIfEmpty(to).Min();

    void MoveWorld(ref Matrix4x4 world, Motion motion, float frames) => world.Translation += motion.Move(frames, motion.ByCharacter ? TurnOnly(system.Actor.Base) : world);

    void MoveLocal(ref Matrix4x4 place, Motion motion, float frames)
    {
        if (!motion.ByCharacter) { place.Translation += motion.Move(frames, place); return; }
        Matrix4x4 frame = Frame(), world = place * frame;
        Vector3 step = motion.Move(frames, TurnOnly(system.Actor.Base));
        world.Translation += step;
        if (Matrix4x4.Invert(frame, out Matrix4x4 back)) place = world * back; else place.Translation += step;
    }

    /// <summary>Where it was at an earlier frame, found by moving from the start again.</summary>
    Matrix4x4 WorldAt(float time)
    {
        if (Pinned) return World;
        List<Motion> again = Motions();
        Matrix4x4 place = worldStart;
        float from = 0;
        if (followedAtStart && !(time >= leftAt))
        {
            float moves = again.Find(m => m.Used && m.Moves && m.Start <= time)?.Start ?? -1;
            place = localStart;
            for (float to = moves < 0 ? time : moves, next; from < to; from = next)
            {
                next = NextStart(again, from, to);
                if (again.FindLast(m => m.Used && m.Start <= from) is { } motion) MoveLocal(ref place, motion, next - from);
            }
            place *= Frame();
            if (moves < 0) return place;
        }
        else if (followedAtStart) (from, place) = (leftAt!.Value, leftFrom);
        again = Motions();
        for (float next; from < time; from = next)
        {
            next = NextStart(again, from, time);
            if (again.FindLast(m => m.Used && m.Start <= from) is { } motion) MoveWorld(ref place, motion, next - from);
        }
        return place;
    }

    Matrix4x4 BonePlace() => record?.Bone is { } bone && bones.TryGet(bone, out Matrix4x4 place) ? place : bones.Base;

    /// <summary>What it follows: its bone, or the character's direction with the turns that the bone made since the start.</summary>
    Matrix4x4 Frame()
    {
        if (record is null) return Matrix4x4.Identity;
        Matrix4x4 bone = BonePlace();
        if (!record.ByCharacter) return bone;
        Matrix4x4 turned = Matrix4x4.Invert(firstTurn, out Matrix4x4 back) ? back * CharacterTurn(bone) : Matrix4x4.Identity;
        Matrix4x4 frame = turned * TurnOnly(bones.Base);
        frame.Translation = bone.Translation;
        return frame;
    }

    /// <summary>The turn of a bone as seen from the character.</summary>
    Matrix4x4 CharacterTurn(Matrix4x4 bone) => Matrix4x4.Invert(TurnOnly(bones.Base), out Matrix4x4 back) ? TurnOnly(bone) * back : TurnOnly(bone);

    Matrix4x4 StartTurn(Matrix4x4 bone)
    {
        // The DLL goes through degrees and back, which changes the last digits.
        float x = Degrees(record!.Turn.X), y = Degrees(record.Turn.Y), z = Degrees(record.Turn.Z);
        switch (record.Facing)
        {
            case 1: return Matrix4x4.Identity;
            case 3:
                Matrix4x4 turn = Matrix4x4.CreateFromQuaternion(Quaternion.CreateFromYawPitchRoll(Radians(y), Radians(x), Radians(z)));
                if (Math.Abs(x) < Tiny && Math.Abs(y) < Tiny && Math.Abs(z) < Tiny) return turn;
                Matrix4x4 seen = CharacterTurn(bone);
                return Matrix4x4.Invert(seen, out Matrix4x4 back) ? seen * turn * back : Matrix4x4.Identity;
            default:
                return Matrix4x4.CreateFromQuaternion(Quaternion.CreateFromYawPitchRoll(Radians(x), 0, Radians(z))) * Matrix4x4.CreateRotationZ(Radians(0 - y));
        }

        static float Degrees(float radians) => (float)(radians * (180 / Math.PI));
        static float Radians(float degrees) => (float)(degrees * (Math.PI / 180));
    }

    /// <summary>At the target, looking away from where it started.</summary>
    Matrix4x4 PlaceAt(Vector3 at)
    {
        const float Near = 1e-8f, SameDirection = 0.999f;
        Matrix4x4 turn = TurnOnly(worldStart);
        Vector3 way = at - worldStart.Translation;
        if (way.LengthSquared() > Near)
        {
            way = Vector3.Normalize(way);
            Vector3 up = Vector3.Normalize(new Vector3(turn.M21, turn.M22, turn.M23));
            if (Math.Abs(Vector3.Dot(up, way)) > SameDirection) up = Math.Abs(way.Y) < SameDirection ? Vector3.UnitY : Vector3.UnitX;
            return Matrix4x4.CreateWorld(at, way, up);
        }
        turn.Translation = at;
        return turn;
    }

    static Matrix4x4 TurnOnly(Matrix4x4 m)
    {
        if (Matrix4x4.Decompose(m, out _, out Quaternion turn, out _)) return Matrix4x4.CreateFromQuaternion(turn);
        m.Translation = default;
        return m;
    }
}
