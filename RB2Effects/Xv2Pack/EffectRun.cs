using System.Numerics;

/// <summary>
/// Plays the script of a pack, as xv2fx_start, xv2fx_event and xv2fx_step do. Time is counted in frames of 1/60 second.
/// </summary>
public sealed class EffectRun(Xv2Pack pack, int seed)
{
    const int MostFramesPerStep = 10, MostFramesPerTick = 8;

    /// <summary>One playing effect. Only those that a script item started have an item.</summary>
    public sealed class Playing(EffectScript.Item? item, EffectLibrary library, EffectList.Effect effect, IBones bones, Matrix4x4 start, int seed, bool onProjectile = false)
    {
        readonly List<EffectPart> parts = [];
        readonly List<(ParticleFile.Node, bool)> flatParticles = [];
        float time;
        int age;
        bool started, stopping;

        public EffectList.Effect Effect => effect;
        public string? Eepk => item?.Eepk;
        public IReadOnlyList<EffectPart> Parts => parts;
        public bool Finished { get; private set; }

        public void Frame()
        {
            if (!started)
            {
                started = true;
                for (int i = 0; i < effect.Parts.Count; i++)
                    if (library.Create(onProjectile && effect.Parts[i].Bone == "" ? effect.Parts[i] with { Bone = EffectPart.StartBone } : effect.Parts[i], bones, start, unchecked((i + 1) * (int)0x9e3779b9 + seed * 31), flatParticles) is { } part) parts.Add(part);
                if (stopping) Stop();
            }
            // A part that ended in the last frame is removed in this one.
            parts.RemoveAll(p => p.Finished);
            foreach (EffectPart part in Enumerable.Reverse(parts)) part.Update(bones); // this order decides which particles are drawn first
            Finished = parts.Count == 0;
        }

        /// <summary>The triangles of trails and particles. Particles that are flat come last, joined by their node.</summary>
        public IEnumerable<BatchDraw> Batches(Vector3 camera, Matrix4x4 view)
        {
            foreach (EffectPart part in Enumerable.Reverse(parts))
                foreach (BatchDraw batch in part switch { TrailPart t => t.Draw(camera, view), ParticlePart p => p.DrawShapes(camera, view), _ => [] }) yield return batch;
            var flat = new Dictionary<(ParticleFile.Node, bool), BatchDraw>();
            foreach (ParticlePart part in Enumerable.Reverse(parts).OfType<ParticlePart>()) part.DrawFlat(camera, view, flat);
            foreach (var kind in flatParticles) if (flat.TryGetValue(kind, out BatchDraw? batch)) yield return batch;
        }

        public void Stop()
        {
            stopping = true;
            foreach (EffectPart part in parts) part.Stop();
        }

        public void MoveTo(Matrix4x4 to)
        {
            start = to;
            foreach (EffectPart part in parts) part.MoveTo(to, bones);
        }

        /// <summary>Runs for one frame of the script, which is more or fewer frames of the effect when it has its own speed.</summary>
        public void Tick()
        {
            time += item!.Speed;
            for (int i = 0; i < MostFramesPerTick && time >= 1 && !Finished; i++, time--) Frame();
            if (item.Stop > 0 && ++age >= item.Stop) Finished = true;
        }
    }

    const float HitDistance = 1.5f;
    const int LongestFlight = 240;
    readonly EffectFiles files = new(pack);
    readonly List<(EffectScript.Item Item, int Frame)> pending = [];
    readonly List<Playing> effects = [], impacts = [];
    readonly OneBone targetBone = new();
    Vector3 target;
    ProjectileSystem? projectiles;
    float time;
    /// <summary>An impact waits until a projectile reaches the target. Without an "impact" item it also comes after LongestFlight.</summary>
    bool impactWaits, impactTimed;
    int impactSince;

    public int Frame { get; private set; }
    public BoneSource Bones { get; } = new(pack.Script);
    public IReadOnlyList<Playing> Effects => effects;
    public IReadOnlyList<Playing> Impacts => impacts;
    /// <summary>Everything that plays, in the order it is drawn.</summary>
    public IEnumerable<Playing> All => effects.Concat(impacts).Concat(Projectiles.Effects);
    public ProjectileSystem Projectiles => projectiles ??= new ProjectileSystem(files, Bones, targetBone,
        unchecked(pack.Script.Entry * 0x127409f ^ (int)0xab02973d ^ pack.Script.Id2 * 0x4f9ffb7 ^ (int)0x9e3779b1 ^ seed * (int)0x9e3779b9));
    /// <summary>The text of xv2fx_run_info.</summary>
    public string Info => $"frame {Frame}: {effects.Count} effects, {impacts.Count} impact effects, {Projectiles.Projectiles.Count} projectiles ({Projectiles.Effects.Count} effects on them), {pending.Count} items pending"
        + (Projectiles.Projectiles.Count == 0 ? "" : $" [{string.Join("; ", Projectiles.Projectiles.Select(p => p.Info))}]");

    /// <summary>Queues every item that waits for this event.</summary>
    public void Event(int bit)
    {
        foreach (EffectScript.Item item in pack.Script.Items) if (item.Bit == bit) pending.Add((item, Frame + Math.Max(0, item.Delay)));
    }

    /// <summary>Set Bones before this. target is where the opponent is.</summary>
    public void Step(float frames, Vector3 target = default)
    {
        this.target = target;
        Matrix4x4 facing = Bones.Base * Matrix4x4.CreateTranslation(-Bones.Base.Translation);
        targetBone.Base = Matrix4x4.CreateRotationY(MathF.PI) * facing * Matrix4x4.CreateTranslation(target);
        Projectiles.PinnedTo = pack.Script.FollowTarget ? target : null;
        frames *= pack.Script.TimeScale;
        if (!(frames > 0)) return;
        time += frames;
        for (int i = 0; i < MostFramesPerStep && time >= 0.9999f; i++, time--) Tick();
        if (time is >= 1 or < 0) time = 0; // time that does not fit in one step is dropped
    }

    void Tick()
    {
        foreach (var (item, _) in pending.Where(p => p.Frame <= Frame))
            switch (item.Kind)
            {
                case "effect": Start(item); break;
                case "function": Projectiles.AddFunction(item.Param); break;
                case "projectile": Shoot(item); break;
                case "impact":
                    if (pack.Script.FollowTarget || Projectiles.Reaches(target, HitDistance)) Impact(); else impactWaits = true;
                    break;
            }
        pending.RemoveAll(p => p.Frame <= Frame);
        foreach (Playing effect in effects) effect.Tick();
        effects.RemoveAll(e => e.Finished);
        foreach (Playing effect in impacts) effect.Frame();
        impacts.RemoveAll(e => e.Finished);
        Projectiles.Tick();
        if (impactWaits && (impactTimed ? Frame - impactSince >= LongestFlight : Projectiles.Reaches(target, HitDistance)))
        {
            impactWaits = impactTimed = false;
            Impact();
        }
        Frame++;
    }

    void Shoot(EffectScript.Item item)
    {
        if (item.Bac is null) return;
        Projectiles.Start(item);
        if (impactWaits || pack.Script.Items.Exists(i => i.Kind == "impact")) return;
        impactWaits = impactTimed = true;
        impactSince = Frame;
    }

    void Impact()
    {
        int count = 0;
        foreach (SkillTimeline.ImpactEffect show in Projectiles.HitAll(target))
        {
            if (files.Effects(show.EepkKind, show.SkillId) is not { } library || library.Find(show.EffectId) is not { } effect) continue;
            impacts.Add(new Playing(null, library, effect, Bones, Matrix4x4.CreateTranslation(target), EffectSeed(4000 + count++, Frame, show.EffectId)));
        }
    }

    int EffectSeed(int index, int frame, int effect) => unchecked(index * 0x466f45d ^ frame * 0x127409f ^ effect * 0x4f9ffb7 ^ (int)(pack.Script.Entry * 0x9e3779b1) ^ seed * (int)0x9e3779b9);

    void Start(EffectScript.Item item)
    {
        if (item.Eepk is null || files.Library(item.Eepk) is not { } library || library.Find(item.Effect) is not { } found) return;
        if (item.Off)
        {
            foreach (Playing playing in effects) if (playing.Effect == found && playing.Eepk == item.Eepk) playing.Stop();
            return;
        }
        var bones = new ItemBones(Bones, item);
        var effect = new Playing(item, library, found, bones, bones.Start, EffectSeed(item.Index, item.Frame, item.Effect));
        float skip = MathF.Round(item.Skip * item.Speed);
        for (int i = 0; i < skip && !effect.Finished; i++) effect.Frame();
        effects.Add(effect);
    }

}

/// <summary>The effect lists and skill timelines of a pack, by name or by the kind and skill number that skill files use.</summary>
public sealed class EffectFiles(Xv2Pack pack)
{
    const int Common = 0, Character = 2;
    readonly Dictionary<string, EffectLibrary?> libraries = [];
    readonly Dictionary<string, SkillTimeline?> timelines = [];

    public EffectLibrary? Effects(int kind, int skill) => kind switch
    {
        Common => pack.Script.CommonEepks.GetValueOrDefault(skill),
        Character => pack.Script.CharaEepk,
        3 or 5 or 6 or 7 or 9 or 12 when skill == pack.Script.Id2 => pack.Script.SkillEepk,
        _ => null
    } is { } name ? Library(name) : null;

    public SkillTimeline? Timeline(int kind, int skill) => kind switch
    {
        Common => pack.Script.CommonBsa,
        3 or 5 or 6 or 7 or 9 when skill == pack.Script.Id2 => pack.Script.SkillBsa,
        _ => null
    } is { } name ? Read(timelines, name, SkillTimeline.Read) : null;

    public EffectLibrary? Library(string name) => Read(libraries, name, file => new EffectLibrary(pack, name, EffectList.Read(file)));

    /// <summary>A file that is missing or cannot be read is left out.</summary>
    T? Read<T>(Dictionary<string, T?> read, string name, Func<byte[], T> parse) where T : class
    {
        if (read.TryGetValue(name, out T? result)) return result;
        try { return read[name] = pack.Files.TryGetValue(name, out ReadOnlyMemory<byte> file) ? parse(file.ToArray()) : null; }
        catch (InvalidDataException) { return read[name] = null; }
    }
}

/// <summary>An .eepk with the files its assets need, which are in the same folder of the pack.</summary>
public sealed class EffectLibrary(Xv2Pack pack, string path, EffectList list)
{
    const int Model = 0, Particles = 1, Trail = 2, Light = 3;
    const int MotionBank = 3, LightBank = 4, MaterialMotion = 8;
    readonly Dictionary<string, AnimationBank?> banks = [];
    readonly Dictionary<string, Model?> models = [];
    readonly Dictionary<string, Dictionary<string, MaterialBank.Material>?> materialFiles = [];
    readonly Dictionary<string, TrailFile?> trails = [];
    readonly Dictionary<string, ParticleFile?> particles = [];
    readonly Dictionary<int, MaterialBank.Material?[]> sharedMaterials = [];

    public EffectList.Effect? Find(int slot) => list.Effects.Find(e => e.Slot == slot);

    /// <summary>Starts a part, or gives null when its asset is missing or of a kind that is not played yet.</summary>
    public EffectPart? Create(EffectList.Part part, IBones bones, Matrix4x4 start, int seed, List<(ParticleFile.Node, bool)> flatParticles)
    {
        if (list.Containers.Find(c => c.Type == part.AssetType)?.Assets.ElementAtOrDefault(part.AssetIndex) is not { } asset) return null;
        AnimationBank[] animations = [.. asset.Files.OfType<string>().Where(f => Is(f, ".ema")).Select(f => Read(f, banks, AnimationBank.Read)).OfType<AnimationBank>()];
        return part.AssetType switch
        {
            Light when animations.FirstOrDefault(b => b.Type == LightBank) is { } bank => new LightPart(part, bones, start, seed, bank),
            Model when asset.Files.OfType<string>().Where(f => Is(f, ".emo")).Select(f => Read(f, models, global::Model.Read)).LastOrDefault(m => m is not null) is { } model =>
                new ModelPart(part, bones, start, seed, model, animations.LastOrDefault(b => b.Type == MotionBank), animations.LastOrDefault(b => b.Type == MaterialMotion),
                    asset.Files.OfType<string>().Where(f => Is(f, ".emm")).Select(f => Read(f, materialFiles, MaterialBank.Read)).LastOrDefault(m => m is not null) ?? [],
                    asset.Files.OfType<string>().LastOrDefault(f => Is(f, ".emb") && File(f) is not null) is { } bank ? Folder + bank : null),
            Trail when asset.Files is [{ } name, ..] && Packed(Trail, name, trails, TrailFile.Read) is { } file => new TrailPart(part, bones, start, seed, file, i => SharedMaterial(Trail, i), SharedTextures(Trail)),
            Particles when asset.Files is [{ } name, ..] && Packed(Particles, name, particles, ParticleFile.Read) is { } file => new ParticlePart(part, bones, start, seed, file, i => SharedMaterial(Particles, i), SharedTextures(Particles), flatParticles),
            _ => null
        };
    }

    /// <summary>Trails and particles are not files of the pack: they are in the first shared file of their container, an archive in .emb form. One that cannot be read is left out.</summary>
    T? Packed<T>(int type, string name, Dictionary<string, T?> read, Func<byte[], T> parse) where T : class
    {
        if (read.TryGetValue(name, out T? asset)) return asset;
        TextureBank.Entry? entry = Shared(type, 0) is { } archive ? TextureBank.Read(archive).Find(e => e.Name.Equals(name, StringComparison.OrdinalIgnoreCase)) : null;
        try { return read[name] = entry is null ? null : parse(entry.Data); }
        catch (InvalidDataException) { return read[name] = null; }
    }

    MaterialBank.Material? SharedMaterial(int type, int slot)
    {
        if (!sharedMaterials.TryGetValue(type, out MaterialBank.Material?[]? all))
        {
            byte[] file = Shared(type, 1) ?? [];
            Dictionary<string, MaterialBank.Material> byName = MaterialBank.Read(file);
            sharedMaterials[type] = all = [.. MaterialBank.Slots(file).Select(n => n is null ? null : byName.GetValueOrDefault(n))];
        }
        return all.ElementAtOrDefault(slot);
    }

    /// <summary>The third shared file of a container has the textures.</summary>
    string? SharedTextures(int type) => SharedName(type, 2) is { } name ? name.Contains('/') ? name : Folder + name : null;

    string? SharedName(int type, int index) => list.Containers.Find(c => c.Type == type)?.SharedFiles.ElementAtOrDefault(index);
    byte[]? Shared(int type, int index) => SharedName(type, index) is { } name ? File(name)?.ToArray() : null;

    string Folder => path[..(path.LastIndexOf('/') + 1)];
    static bool Is(string file, string type) => file.EndsWith(type, StringComparison.OrdinalIgnoreCase);

    T? Read<T>(string name, Dictionary<string, T?> read, Func<byte[], T> parse) where T : class
    {
        if (read.TryGetValue(name, out T? result)) return result;
        try { return read[name] = File(name) is { } file ? parse(file.ToArray()) : null; }
        catch (InvalidDataException) { return read[name] = null; }
    }

    ReadOnlyMemory<byte>? File(string name) => pack.Files.TryGetValue(Folder + name, out ReadOnlyMemory<byte> file) ? file : default(ReadOnlyMemory<byte>?);
}
