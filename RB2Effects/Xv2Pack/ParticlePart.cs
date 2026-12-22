using System.Buffers.Binary;
using System.Numerics;
using NodeType = ParticleFile.NodeType;

/// <summary>A tree of emitters and particles. Everything in it is placed relative to the part, whose own place is World.</summary>
public sealed class ParticlePart : EffectPart
{
    static readonly MaterialBank.Material noMaterial = new("", []);
    readonly Func<int, MaterialBank.Material?> material;
    readonly string? textureBank;
    readonly List<(ParticleFile.Node Node, bool NoGlare)> drawOrder;
    float last;
    int made;

    /// <summary>drawOrder is shared by the parts of an effect: every kind of flat particle, in the order in which the first one of it was made.</summary>
    public ParticlePart(EffectList.Part part, IBones bones, Matrix4x4 start, int seed, ParticleFile file, Func<int, MaterialBank.Material?> material, string? textureBank, List<(ParticleFile.Node, bool)> drawOrder) : base(part, bones, start, seed, Axis(file))
    {
        (File, this.material, this.textureBank, this.drawOrder) = (file, material, textureBank, drawOrder);
        World = Facing(bones);
        Root = new Particle(this, null, Matrix4x4.Identity, default);
        Root.Spawn();
    }

    internal ParticleFile File { get; }
    internal new Random Random => base.Random;
    /// <summary>From 0 to 1. NextSingle would give other values.</summary>
    internal float Any() => (float)Random.NextDouble();
    internal new float Between(float low, float high) => base.Between(low, high);
    internal new bool Releasing => base.Releasing;
    internal new bool ParticlesFollow => base.ParticlesFollow;
    /// <summary>What Visibility was when the part was last drawn. Cones take their colour before that, so they fade one frame late.</summary>
    internal float Shown { get; private set; } = 1;
    /// <summary>Frames since the last update: 0 in the first one and 1 after that.</summary>
    internal float Step { get; private set; }
    /// <summary>Not a node of the file. Its children are the top nodes.</summary>
    public Particle Root { get; }
    public Matrix4x4 World { get; private set; }
    protected override bool CanRelease => true;

    protected override void Play(IBones bones)
    {
        Step = Time - last;
        World = Facing(bones);
        Root.UpdateChildren();
        if (Root.Children.Count == 0) { Finished = true; return; }
        last = Time++;
    }

    /// <summary>Gives a new particle its number.</summary>
    internal int Register(ParticleFile.Node node)
    {
        if (Particle.IsFlat(node) && !drawOrder.Contains((node, NoGlare))) drawOrder.Add((node, NoGlare));
        return made++;
    }

    /// <summary>Lines and cones, each on its own. Embedded meshes are not drawn: the DLL reads them and then never uses them.</summary>
    public IEnumerable<BatchDraw> DrawShapes(Vector3 camera, Matrix4x4 view)
    {
        if (!Look(camera)) yield break;
        foreach (Particle particle in Living(Root).Where(p => p.Node!.Type == NodeType.Emission && !Particle.IsFlat(p.Node)).OrderBy(p => p.Number))
            if (particle.Shape(camera, view) is { Count: > 0 } vertices) yield return Batch(particle.Node!, vertices);
    }

    /// <summary>Flat particles, joined in one batch for all of their kind in the effect.</summary>
    public void DrawFlat(Vector3 camera, Matrix4x4 view, Dictionary<(ParticleFile.Node, bool), BatchDraw> batches)
    {
        if (!Look(camera)) return;
        foreach (Particle particle in Living(Root).Where(p => Particle.IsFlat(p.Node!)))
        {
            if (particle.Quad(camera, view) is not { } quad) continue;
            if (!batches.TryGetValue((particle.Node!, NoGlare), out BatchDraw? batch)) batches[(particle.Node!, NoGlare)] = batch = Batch(particle.Node!, []);
            batch.Vertices.AddRange(quad);
        }
    }

    bool Look(Vector3 camera)
    {
        float visible = Finished ? 0 : Visibility(camera);
        Shown = visible == 0 ? 1 : visible;
        return visible > 0;
    }

    BatchDraw Batch(ParticleFile.Node node, List<BatchVertex> vertices)
    {
        const int NoTexture = 255, MaterialAt = 0xb0 - 0xa0;
        byte[]? texture = node.Textures is [>= 0 and var index, ..] && index < File.Textures.Count ? File.Textures[index].Raw : null;
        return new BatchDraw(material(BinaryPrimitives.ReadUInt16LittleEndian(node.Data.AsSpan(MaterialAt))) ?? noMaterial, node.SubType switch { Particle.Cone => BatchKind.ConeParticle, Particle.Line => BatchKind.LineParticle, _ => BatchKind.FlatParticle }, textureBank, texture is { } t && t[1] != NoTexture ? t : null, vertices, null, NoGlare);
    }

    /// <summary>The newest first, and children before the node they came from.</summary>
    static IEnumerable<Particle> Living(Particle parent) => Enumerable.Reverse(parent.Children).SelectMany(c => Living(c).Append(c));

    public override void Stop()
    {
        base.Stop();
        if (Finished) Root.Children.Clear();
    }

    /// <summary>The way the emitters point, which is what is aimed at the next bone.</summary>
    static Vector3 Axis(ParticleFile file)
    {
        Vector3 sum = default;
        foreach (ParticleFile.Node node in file.Nodes.Where(n => n.Type == NodeType.Emitter))
        {
            Vector3 up = Vector3.TransformNormal(Vector3.UnitY, Particle.Rotation(new Vector3(node.Values[0x60].Fixed)));
            if (up.LengthSquared() >= 1e-6f) sum += Math.Max(1, (int)BinaryPrimitives.ReadUInt16LittleEndian(node.Head.AsSpan(0x34))) * Vector3.Normalize(up);
        }
        return sum.LengthSquared() >= 1e-6f ? Vector3.Normalize(sum) : Vector3.UnitY;
    }
}

/// <summary>One living node: an empty one, an emitter or a visible particle. It can have children of its own.</summary>
public sealed class Particle
{
    public enum Phase { Waiting, Alive, Ending, Gone }
    [Flags] enum Flag { Loop = 2, NoSpin = 8, Hidden = 0x800, TwoSizes = 0x1000, SecondColor = 0x4000 }
    /// <summary>Bits of byte 0x22 of the node.</summary>
    [Flags] enum Option { InOrderOrMirrored = 0x10, RandomAxis = 0x40 }
    internal const int Cone = 3, Mesh = 4, Line = 5;
    const int Upright = 1, BorderOnly = 2, Acceleration = 5;
    const float FramesPerSecond = 60;

    readonly ParticlePart part;
    readonly ParticleFile.Node? node;
    readonly Matrix4x4 origin;
    readonly int delay, life, interval;
    readonly Vector3 moreOffset, moreTurn;
    readonly float moreRadius, moreHeight; // emitters
    readonly Vector4 moreColor;
    readonly Vector3 moreSize;
    readonly float moreSpin;
    bool loops;
    float untilNext, order;
    List<ParticleShape.ConeStep> coneSteps = [];
    ParticleLook coneLook;
    Matrix4x4 moved = Matrix4x4.Identity;

    internal Particle(ParticlePart part, ParticleFile.Node? node, Matrix4x4 origin, Vector3 velocity)
    {
        (this.part, this.node, this.origin, Velocity) = (part, node, origin, velocity);
        if (node is null) return;
        SpawnWorld = part.World;
        Number = part.Register(node);
        delay = U8(0x2c) + part.Random.Next(U8(0x2d) + 1);
        life = U16(0x28) + part.Random.Next(U16(0x2a) + 1);
        part.Random.Next(U16(0x36) + 1); // the DLL picks a number of children here and never uses it
        interval = U8(0x2e) + part.Random.Next(U8(0x2f) + 1);
        moreOffset = new Vector3(UpTo(0x50), UpTo(0x54), UpTo(0x58));
        moreTurn = new Vector3(UpTo(0x70), UpTo(0x74), UpTo(0x78));
        loops = Has(Flag.Loop);
        if (node.Type == NodeType.Emitter)
        {
            moreRadius = node.SubType switch { 0 => 0, 1 => UpTo(0xa4), _ => UpTo(0xbc) };
            if (node.SubType > 1) moreHeight = UpTo(0xc4);
        }
        if (node.Type != NodeType.Emission) return;

        moreColor = new Vector4(UpTo(0xe0), UpTo(0xe4), UpTo(0xe8), UpTo(0xec));
        moreSize = part.Any() * new Vector3(F32(0xbc), F32(0xc4), F32(0xcc));
        bool spins = node.SubType is not (1 or Cone);
        float turn = spins ? UpTo(0x114) : 0;
        moreSpin = spins ? UpTo(0x11c) : 0;
        Spin = (spins ? F32(0x110) : 0) + turn;
        if (HasOption(Option.InOrderOrMirrored)) Mirrored = part.Random.Next(2) == 0;
        if (HasOption(Option.RandomAxis)) SpinAxis = new Vector3(part.Any(), part.Any(), part.Any());
        if (node.Textures is [>= 0 and var index, ..] && index < part.File.Textures.Count) Texture = new TextureScroll(part.File.Textures[index]);
        if (node.SubType != Cone) return;
        ConeFrames = U16(0x110) + part.Random.Next(U16(0x112) + 1);
        if (ConeFrames < 1) ConeFrames = life;
    }

    public ParticleFile.Node? Node => node;
    /// <summary>Counts up over the particles of a part.</summary>
    internal int Number { get; }
    internal static bool IsFlat(ParticleFile.Node node) => node is { Type: NodeType.Emission, SubType: < Cone };
    public List<Particle> Children { get; } = [];
    public Phase State { get; private set; }
    public float Age { get; private set; }
    /// <summary>Age from 0 to 1, which is the time of every animated value.</summary>
    public float Progress { get; private set; }
    public Vector3 Velocity { get; private set; }
    public Matrix4x4 Turn { get; private set; } = Matrix4x4.Identity;
    public Matrix4x4 Place { get; private set; } = Matrix4x4.Identity;
    /// <summary>Where the part was when this was made. The particle stays relative to that unless the part has bit 4 of byte 32.</summary>
    public Matrix4x4 SpawnWorld { get; } = Matrix4x4.Identity;
    /// <summary>Degrees around the axis that faces the camera.</summary>
    public float Spin { get; private set; }
    public Vector3 SpinAxis { get; }
    public bool Mirrored { get; }
    /// <summary>One size for both directions, or a width and height in Y and Z.</summary>
    public Vector3 Size { get; private set; } = new(0.5f);
    public Vector4 Color { get; private set; }
    public Vector4 SecondColor { get; private set; }
    public TextureScroll? Texture { get; }
    /// <summary>Frames until an extruded cone has its full length.</summary>
    public int ConeFrames { get; }

    /// <summary>Makes the children that this node may still have.</summary>
    internal void Spawn()
    {
        if (node is { Type: NodeType.Emission, SubType: 4 }) return; // a mesh has no children
        foreach (ParticleFile.Node child in node?.Children ?? part.File.Nodes)
        {
            int most = BinaryPrimitives.ReadInt16LittleEndian(child.Head.AsSpan(0x26));
            for (int i = 0; i < (node is null ? 1 : U16(0x34)); i++)
            {
                if (node is null ? child.Type == NodeType.Empty : most > 0 && Children.Count(c => c.node == child) >= most)
                {
                    if (node is null) return; // as in the DLL, an empty node at the top also stops the ones after it
                    break;
                }
                Vector3 velocity = node?.Type == NodeType.Emission ? Velocity : default;
                Matrix4x4 from = node?.Type == NodeType.Emitter ? Emit(out velocity) : Matrix4x4.Identity;
                Children.Add(new Particle(part, child, from * Turn * Place, velocity));
            }
        }
    }

    internal void UpdateChildren()
    {
        for (int i = Children.Count - 1; i >= 0; i--)
        {
            Children[i].Update();
            if (Children[i].State == Phase.Gone) Children.RemoveAt(i);
        }
    }

    void Update()
    {
        Texture?.Update(part.Step, part.Random);
        Live();
        if (State == Phase.Alive && node!.Type == NodeType.Emission) Look();
        if (State == Phase.Alive && node!.Type == NodeType.Emitter && part.Step > 0)
        {
            if (untilNext <= 0) { Spawn(); untilNext = interval; }
            else untilNext -= part.Step;
        }
        UpdateChildren();
        Age += part.Step;
        if (State == Phase.Ending && Children.Count == 0) State = Phase.Gone;
    }

    void Live()
    {
        bool empty = node!.Type == NodeType.Empty, visible = node.Type == NodeType.Emission;
        if (State == Phase.Waiting && delay <= Age)
        {
            (State, Age) = (Phase.Alive, 0);
            if (empty && !loops) Spawn();
        }
        if (part.Releasing && loops)
        {
            (State, loops) = (Phase.Ending, false);
            if (visible) Spawn();
            return;
        }
        if (State != Phase.Alive) return;
        if (life <= Age)
        {
            if (!loops)
            {
                State = Phase.Ending;
                if (visible || empty) Spawn();
                return;
            }
            Age = 0;
        }
        Progress = life < 1 ? 0 : Age / life;
        foreach (ParticleFile.Modifier modifier in node.Modifiers.Where(m => m.Kind == Acceleration))
            Velocity += modifier.Values[(1, 0)].At(Progress)[0] * (new Vector3(modifier.Values[(0, 0)].At(Progress)) / FramesPerSecond) * part.Step;
        moved *= Matrix4x4.CreateTranslation(Velocity / FramesPerSecond * part.Step);
        // An upright plane stands on its position instead of around it.
        Matrix4x4 stand = node is { Type: NodeType.Emission, SubType: Upright } && U8(0x23) == 0 ? Matrix4x4.CreateTranslation(0, (Size.Z + moreSize.Z) * 0.5f, 0) : Matrix4x4.Identity;
        Place = moved * stand * origin * Matrix4x4.CreateTranslation(new Vector3(Value(0x40)) + moreOffset);
        Turn = Rotation(new Vector3(Value(0x60)) + moreTurn);
    }

    void Look()
    {
        if (!Has(Flag.NoSpin)) Spin += (Value(0x118)[0] + moreSpin) * part.Step;
        float size = Value(0xb8)[0] + moreSize.X;
        Size = Has(Flag.TwoSizes) ? new Vector3(size, Value(0xc0)[0] + moreSize.Y, Value(0xc0)[1] + moreSize.Z) : new Vector3(size);
        Color = Tint(0xd0, 0xdc);
        if (Has(Flag.SecondColor)) SecondColor = Tint(0xf0, 0xfc);
        if (node!.SubType == Cone) { coneSteps = ConeSteps(); coneLook = Appearance(true); }

        Vector4 Tint(int rgb, int alpha) => Vector4.Clamp(new Vector4(new Vector3(Value(rgb)), Value(alpha)[0]) + moreColor, Vector4.Zero, Vector4.One);
    }

    bool Visible => State == Phase.Alive && !Has(Flag.Hidden);

    internal BatchVertex[]? Quad(Vector3 camera, Matrix4x4 view)
    {
        if (!Visible) return null;
        Matrix4x4 place = Offset(Facing(camera, view), camera);
        return float.IsFinite(place.M41) && float.IsFinite(place.M11) && float.IsFinite(place.M22) ? ParticleShape.Quad(place, Size, Appearance(false)) : null;
    }

    internal List<BatchVertex> Shape(Vector3 camera, Matrix4x4 view)
    {
        if (!Visible || node!.SubType == Mesh) return [];
        if (node.SubType == Cone) return ParticleShape.Cone(Offset(Turn * Place * World, camera), coneSteps, coneLook with { Uv = Uv, UvSize = UvSize });

        ParticleShape.Ribbon kind = U8(0x22) switch
        {
            var o when (o & 2) != 0 => FacingMode == ToOrigin ? ParticleShape.Ribbon.Upright : ParticleShape.Ribbon.Deep,
            var o when o == 0 || (o & 1) != 0 => ParticleShape.Ribbon.Flat,
            _ => ParticleShape.Ribbon.Wall
        };
        Matrix4x4 place = kind switch
        {
            ParticleShape.Ribbon.Deep => Free(),
            ParticleShape.Ribbon.Upright => Spun(),
            _ when FacingMode != NotTurned => Facing(camera, view),
            ParticleShape.Ribbon.Flat => Turn * Place * World,
            _ => Spun()
        };
        Vector2[] points = [.. node.Shape!.Points.Select(p => new Vector2(p[0], p[1]) * Size.Y)];
        return ParticleShape.Line(Offset(place, camera), points, Size.Z, kind, Appearance(true));
    }

    const int ToCamera = 0, ToOrigin = 1, NotTurned = 2;
    int FacingMode => node!.SubType switch { < 2 => U8(0x23), Line => U16(0x122), _ => NotTurned };
    float SignedSpin => Mirrored ? -Spin : Spin;
    /// <summary>Where the part is, or was when this particle was made, with the scale of the part.</summary>
    Matrix4x4 World => Matrix4x4.CreateScale(part.Scale) * PartWorld;
    Matrix4x4 PartWorld => part.ParticlesFollow ? part.World : SpawnWorld;

    Matrix4x4 Facing(Vector3 camera, Matrix4x4 view)
    {
        Matrix4x4 scale = Matrix4x4.CreateScale(part.Scale), spin = Matrix4x4.CreateFromAxisAngle(-Vector3.UnitZ, Radians(0 - SignedSpin)), turned;
        Matrix4x4 around = Matrix4x4.CreateFromAxisAngle(Vector3.UnitY, MathF.PI);
        if (FacingMode == ToCamera && node!.SubType == Upright)
        {
            // Stands along its own Y axis and turns around it.
            Matrix4x4 at = Place * PartWorld;
            turned = around * Matrix4x4.CreateConstrainedBillboard(at.Translation, camera, new Vector3(at.M21, at.M22, at.M23), -Vector3.UnitY, Vector3.Zero) * scale;
            turned.Translation = Vector3.Transform(Place.Translation * part.Scale, PartWorld);
        }
        else if (FacingMode == ToCamera)
        {
            Matrix4x4.Invert(view, out Matrix4x4 back);
            turned = around * spin * back * scale;
            turned.Translation = Vector3.Transform(Place.Translation * part.Scale, PartWorld);
        }
        else if (FacingMode == ToOrigin)
        {
            // Turns to where the part is.
            Vector3 at = (Place * World).Translation;
            turned = spin * Matrix4x4.CreateBillboard(at, PartWorld.Translation, Vector3.UnitY, Vector3.Zero);
            turned.Translation = Vector3.Zero;
            turned *= scale;
            turned.Translation = at;
        }
        else turned = Free();
        return turned;
    }

    /// <summary>Turned by its own animation and spinning around the axis in the file. A random axis takes the degrees as if they were radians.</summary>
    Matrix4x4 Free()
    {
        Matrix4x4.Decompose(Place, out Vector3 scale, out _, out Vector3 at);
        Vector3 axis = node!.SubType is 2 or Mesh ? new Vector3(F32(0x120), F32(0x124), F32(0x128)) : default, random = (axis + SpinAxis) * SignedSpin;
        Quaternion spin = HasOption(Option.RandomAxis) ? Quaternion.CreateFromYawPitchRoll(random.Y, random.X, random.Z) : Quaternion.CreateFromAxisAngle(axis, Radians(SignedSpin));
        return Matrix4x4.CreateFromQuaternion(spin) * Turn * (Matrix4x4.CreateTranslation(at) * Matrix4x4.CreateScale(scale) * World);
    }

    /// <summary>Only spins around the Y axis of the world.</summary>
    Matrix4x4 Spun()
    {
        Matrix4x4.Decompose(Place, out Vector3 scale, out _, out _);
        Matrix4x4 turned = Matrix4x4.CreateRotationY(Radians(SignedSpin)) * Matrix4x4.CreateScale(scale) * Matrix4x4.CreateScale(part.Scale);
        turned.Translation = Vector3.Transform(Place.Translation, PartWorld);
        return turned;
    }

    /// <summary>Moves it away from the camera, or closer when the number is negative.</summary>
    Matrix4x4 Offset(Matrix4x4 place, Vector3 camera) => F32(0xa4) is not 0 and var distance ? place * Matrix4x4.CreateTranslation(distance * Vector3.Normalize(place.Translation - camera)) : place;

    Vector2 Uv => Texture?.Offset ?? Vector2.Zero;
    Vector2 UvSize => Texture?.Scale ?? Vector2.One;

    ParticleLook Appearance(bool twice)
    {
        Vector4 color = Bytes(Color), second = Has(Flag.SecondColor) && !Has(Flag.NoSpin) ? Bytes(SecondColor) : color;
        return new ParticleLook(Uv, UvSize, color, second);

        Vector4 Bytes(Vector4 c)
        {
            c = ParticleShape.Bytes(c with { W = c.W * part.Shown });
            return twice ? ParticleShape.Bytes(c) : c; // rounded down again, as the DLL does for everything that is not a quad
        }
    }

    /// <summary>The part of an extruded cone that shows. It grows from its last point.</summary>
    List<ParticleShape.ConeStep> ConeSteps()
    {
        List<float[]> points = node!.Shape!.Points;
        // A first point of (1, 0, 0, 0) is added, but only when all four numbers differ from that.
        if (points.Count > 0 && Vector4.Abs(new Vector4(points[0]) - Vector4.UnitX) is var d && MathF.Min(MathF.Min(d.X, d.Y), MathF.Min(d.Z, d.W)) >= 1e-5) points = [[1, 0, 0, 0], .. points];
        int step = Math.Max(1, U16(0x114)), last = points.Count - 1, count = points.Count;
        if (ConeFrames > 0) count = Math.Max(2, Math.Min(count, 1 + (int)MathF.Floor(last * MathF.Min(1, ((int)MathF.Floor(Age / step) * step + (float)step) / ConeFrames))));
        bool turned = BinaryPrimitives.ReadInt16LittleEndian(Bytes(0x118)) == 1;
        return [.. Enumerable.Range(Math.Max(0, points.Count - count), Math.Min(count, points.Count)).Select(i =>
        {
            float[] p = points[i];
            float along = last < 1 ? 0 : i / (float)last, left = p[0] * Size.Y, right = p[1] * Size.X;
            if (turned) (left, right) = (right, left);
            return new ParticleShape.ConeStep(new Vector3((turned ? -p[3] : p[3]) * Size.Y, MathF.Max(Size.X, Size.Y) * along, p[2] * Size.Z), MathF.Max(1e-4f, left), MathF.Max(1e-4f, right), along);
        })];
    }

    /// <summary>Picks a place on the emitter for a new child. The child is moved along its own Y axis, which tilts away from the middle.</summary>
    Matrix4x4 Emit(out Vector3 velocity)
    {
        float tilt, distance;
        Vector3 at;
        if (node!.SubType == 1)
        {
            distance = Value(0xa0)[0] + moreRadius;
            at = Circle(AnyAngle(), 1e-5f);
            tilt = -part.Random.Next(361);
        }
        else
        {
            tilt = Value(0xb0)[0] + UpTo(0xb4);
            distance = Value(0xa0)[0] + UpTo(0xa4);
            if (node.SubType == 0)
            {
                const float LeastTilt = 5;
                tilt = tilt > 0 ? part.Between(LeastTilt, tilt) : part.Between(tilt, -LeastTilt);
                float radius = part.Any();
                at = Circle(AnyAngle(), radius);
            }
            else at = BinaryPrimitives.ReadInt32LittleEndian(node.Data.AsSpan(0xc8 - 0xa0)) == 0 ? OnCircle() : OnSquare();
        }
        Quaternion lean = Quaternion.CreateFromAxisAngle(Vector3.Normalize(new Vector3(-at.Z, 0, at.X)), Radians(-tilt));
        Matrix4x4 place = Matrix4x4.CreateTranslation(0, distance, 0) * Matrix4x4.CreateFromQuaternion(lean) * (node.SubType == 0 ? Matrix4x4.Identity : Matrix4x4.CreateTranslation(at));
        velocity = new Vector3(0, Value(0xa8)[0] + UpTo(0xac), 0);
        return place;
    }

    bool InOrder => HasOption(Option.InOrderOrMirrored) && node!.SubType == BorderOnly;

    Vector3 OnCircle()
    {
        float radius = Value(0xb8)[0] + moreRadius;
        Vector3 at;
        if (InOrder)
        {
            at = Vector3.Transform(new Vector3(radius, 0, 0), Matrix4x4.CreateRotationY(Radians(-order * 360)));
            NextInOrder();
        }
        else
        {
            float distance = part.Between(0, radius);
            at = Circle(AnyAngle(), distance);
        }
        return node!.SubType == BorderOnly ? Vector3.Normalize(at) * radius : at;
    }

    Vector3 OnSquare()
    {
        float x = Value(0xb8)[0] + moreRadius, z = Value(0xc0)[0] + moreHeight;
        if (InOrder)
        {
            (x, z) = (int)(order * 4) switch
            {
                0 => (-x, order * 4 * (-z - z) + z),
                1 => ((x - -x) * (order - 0.25f) * 4 + -x, -z),
                2 => (x, -z + (z - -z) * (order - 0.5f) * 4),
                3 => (4 * (order - 0.75f) * (-x - x) + x, z),
                _ => (0, 0)
            };
            NextInOrder();
        }
        else if (node!.SubType != BorderOnly) { x = part.Between(-x, x); z = part.Between(-z, z); }
        else
            switch (part.Random.Next(4))
            {
                case 0: x = -x; z = part.Between(-z, z); break;
                case 1: z = part.Between(-z, z); break;
                case 2: x = part.Between(-x, x); z = -z; break;
                default: x = part.Between(-x, x); break;
            }
        return new Vector3(x, 0, z);
    }

    void NextInOrder()
    {
        order += F32(0xcc);
        if (order > 1) order -= 1;
    }

    float AnyAngle() => Radians(part.Random.Next(361));
    static Vector3 Circle(float angle, float radius) => new((float)Math.Cos(angle) * radius, 0, (float)Math.Sin(angle) * radius);
    static float Radians(float degrees) => (float)(degrees * (Math.PI / 180));
    internal static Matrix4x4 Rotation(Vector3 degrees) => Matrix4x4.CreateFromQuaternion(Quaternion.CreateFromYawPitchRoll(Radians(degrees.Y), Radians(degrees.X), Radians(degrees.Z)));

    float[] Value(int offset) => node!.Values[offset].At(Progress);
    float UpTo(int offset) => part.Between(0, F32(offset));
    bool Has(Flag flag) => (U16(0x20) & (int)flag) != 0;
    bool HasOption(Option option) => (U8(0x22) & (int)option) != 0;
    int U8(int offset) => node!.Head[offset];
    int U16(int offset) => BinaryPrimitives.ReadUInt16LittleEndian(Bytes(offset));
    float F32(int offset) => BinaryPrimitives.ReadSingleLittleEndian(Bytes(offset));
    ReadOnlySpan<byte> Bytes(int offset) => offset < node!.Head.Length ? node.Head.AsSpan(offset) : offset < node.Head.Length + node.Data.Length ? node.Data.AsSpan(offset - node.Head.Length) : node.Shape!.Head.AsSpan(offset - 0x110);
}

/// <summary>Which part of a texture a particle shows.</summary>
public sealed class TextureScroll(ParticleFile.TextureUse texture)
{
    const int Moving = 1, Frames = 2, Loop = 1, AnyFrame = 2;
    float time;

    public float Frame { get; private set; }
    public Vector2 Offset { get; private set; }
    public Vector2 Scale { get; private set; } = Vector2.One;

    internal void Update(float step, Random random)
    {
        if (texture.Type == Moving) { Offset += step * new Vector2(texture.ScrollU, texture.ScrollV); return; }
        int count = texture.Frames.Count;
        if (count == 0) { Offset = Vector2.Zero; time += step; return; }
        if (texture.Type == Frames && BitConverter.SingleToInt32Bits(texture.Frames[(int)Frame][0]) < time)
        {
            Frame = (texture.Raw[2] & 15) switch
            {
                AnyFrame => random.Next(count),
                Loop => Frame >= count - 1 ? 0 : Frame + 1,
                _ => Frame < count - 1 ? Frame + step : Frame
            };
            time = 0;
        }
        float[] frame = texture.Frames[(int)Frame];
        (Offset, Scale) = (new Vector2(frame[1], frame[2]), new Vector2(frame[3], frame[4]));
        time += step;
    }
}
