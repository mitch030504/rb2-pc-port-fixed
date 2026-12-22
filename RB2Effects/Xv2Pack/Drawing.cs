using System.Numerics;

/// <summary>One draw call, as xv2fx_command returns it. Program and textures are numbers in the lists of the pack.</summary>
public sealed class DrawCommand
{
    public const int Slots = 9, TextureSlots = 16, None = -1, SceneTexture = -2, DepthTexture = -3;

    public int Program { get; init; }
    public Matrix4x4 World { get; init; }
    /// <summary>Per slot the constants for the vertex and pixel program, null for a slot that is not used.</summary>
    public float[]?[] VertexConstants { get; } = new float[]?[Slots];
    public float[]?[] PixelConstants { get; } = new float[]?[Slots];
    public int[] Textures { get; } = [.. Enumerable.Repeat(None, TextureSlots)];
    /// <summary>Address modes in bits 0-1 (U) and 2-3 (V): 0 repeat, 1 and 2 as in the file. Bits 4 and 6 are for the filters. 0x100 is for the scene.</summary>
    public int[] Samplers { get; } = [.. Enumerable.Repeat(None, TextureSlots)];
    /// <summary>17 numbers per vertex: position, normal, tangent, UV, colour, second UV.</summary>
    public required float[] Vertices { get; init; }
    public int[] Indices { get; init; } = [];
    /// <summary>0 normal, 1 and 2 as AlphaBlendType says, 3 anything else.</summary>
    public byte Blend { get; set; }
    /// <summary>0 both sides, 1 and 2 one side.</summary>
    public byte Cull { get; set; }
    public bool DepthTest { get; set; }
    public bool DepthWrite { get; set; }
    public bool Glare { get; init; }
    public bool LowResolution { get; set; }
}

/// <summary>A piece of a model that a part wants to draw.</summary>
public sealed record ModelDraw(MaterialBank.Material Material, MaterialState? State, Matrix4x4 World, Matrix4x4[]? Bones, Model.Mesh Mesh, Model.Piece Piece, Model.TextureUse[] Textures, string? TextureBank, float Fade, bool NoGlare);

public enum BatchKind { FlatParticle, LineParticle, ConeParticle, Trail }

public readonly record struct BatchVertex(Vector3 Position, Vector3 Normal, Vector2 Uv, Vector4 Color);

/// <summary>Triangles of a trail or of particles, already placed in the world. Texture is the record of the file it came from. SecondScroll replaces that of the material.</summary>
public sealed record BatchDraw(MaterialBank.Material Material, BatchKind Kind, string? TextureBank, byte[]? Texture, List<BatchVertex> Vertices, Vector2? SecondScroll, bool NoGlare);

/// <summary>
/// Turns what a run shows into draw calls, as xv2fx_draw does. A block of constants keeps its values until it is written again, also from one frame to the next, so every run needs its own.
/// </summary>
public sealed class Renderer(Xv2Pack pack)
{
    const int VertexSize = 17, MostBones = 24, SceneSampler = 0x100, DepthSlot = 10, SceneSlot = 11, Refracting = 6;
    static readonly int[] VertexSizes = [0x280, 0x20, 0x190, 0x1a0, 0, 0, 0, 0, 0x30], PixelSizes = [0x80, 0x10, 0x240, 0, 0x110, 0, 0, 0, 0x10];

    readonly Constants[] vertex = [.. VertexSizes.Select(s => new Constants(s))], pixel = [.. PixelSizes.Select(s => new Constants(s))];
    readonly Dictionary<string, int> programs = Index(pack.Programs), textures = Index(pack.Textures);
    readonly List<DrawCommand> commands = [];
    /// <summary>The second texture. A piece without one keeps that of the piece before it, as in the DLL.</summary>
    (int Texture, int Sampler) second;
    bool usesScene;

    public IReadOnlyList<DrawCommand> Commands => commands;

    public void Draw(EffectRun run, Matrix4x4 viewProjection, Matrix4x4 view, Vector3? camera)
    {
        commands.Clear();
        second = (DrawCommand.None, DrawCommand.None);
        Vector3 eye = camera ?? (Matrix4x4.Invert(view, out Matrix4x4 inverse) ? inverse.Translation : default);
        ModelDraw[] models = [.. run.All.SelectMany(e => Enumerable.Reverse(e.Parts)).OfType<ModelPart>().SelectMany(p => p.Draw(eye))];
        BatchDraw[] batches = [.. run.All.SelectMany(e => e.Batches(eye, view))
            .OrderBy(b => b.Kind == BatchKind.FlatParticle).ThenBy(b => Group(b.Material) is >= Refracting and var group ? (int)Parameter(b.Material, "AlphaBlendType") is >= 0 and <= 2 ? group : 0 : 0)];
        if (models.Length + batches.Length == 0) return;
        usesScene = models.Select(m => m.Material).Concat(batches.Select(b => b.Material)).Any(m => Refracts(m.Shader));
        pixel[0].Write((0x70, new Vector4(0.9f, 0.9f, 0.9f, 0.95f)));
        pixel[4].Write((0xd0, Vector4.One));

        // Mirrored views show the other side of every triangle.
        bool flipped = viewProjection.M13 * (viewProjection.M21 * viewProjection.M32 - viewProjection.M22 * viewProjection.M31)
            + ((viewProjection.M22 * viewProjection.M33 - viewProjection.M23 * viewProjection.M32) * viewProjection.M11
            - (viewProjection.M33 * viewProjection.M21 - viewProjection.M23 * viewProjection.M31) * viewProjection.M12) > 0;
        // The sorting keeps this order between equals: models before batches.
        var order = models.Select(m => (m.Material, Depth: Depth(m, view), Add: (Action)(() => Add(m, viewProjection, view, eye, flipped))))
            .Concat(batches.Select(b => (b.Material, Depth: Depth(b, view), Add: (Action)(() => Add(b, viewProjection, view, flipped)))));
        foreach (var item in order.OrderBy(d => Layer(d.Material)).ThenBy(d => Group(d.Material)).ThenBy(d => d.Depth)) item.Add();
    }

    void Add(ModelDraw draw, Matrix4x4 viewProjection, Matrix4x4 view, Vector3 eye, bool flipped)
    {
        MaterialBank.Material material = draw.Material;
        if (!programs.TryGetValue(material.Shader, out int program) || Texture(draw, 0) is not { } first) return;
        float[] vertices = Vertices(draw.Mesh, draw.Bones);
        SetCamera(draw.World * viewProjection, draw.World * view);
        Vector4 Scale(int i) => i < draw.Textures.Length ? new(BitConverter.ToSingle(draw.Textures[i].Raw, 4), BitConverter.ToSingle(draw.Textures[i].Raw, 8), 0, 0) : default;
        vertex[1].Write((0x10, Scale(0) with { Z = Scale(1).X, W = Scale(1).Y }));
        vertex[2].Write((0x110, new Vector4(Matrix4x4.Invert(draw.World, out Matrix4x4 inverse) ? Vector3.Transform(eye, inverse) : eye, 1)));
        vertex[3].Write([.. Enumerable.Range(0, 2).Select(i => (0x10 + i * 16, draw.State?.Scroll[i] ?? new Vector4(Value($"TexScrl{i}U"), Value($"TexScrl{i}V"), 0, 0))),
            .. Enumerable.Range(0, 4).Select(i => (0x50 + i * 16, draw.State?.Color[i] ?? Values($"MatCol{i}", "RGBA"))), .. Shared(material)]);
        vertex[8].Write((0x20, Values("VsFlag", "0123")));
        pixel[2].Write((0x210, Values("MatScale0", "XYZW", 1)), (0x220, Values("MatScale1", "XYZW", 1)));
        if (pixel[4].Get(0xdc) != draw.Fade) pixel[4].Write((0xd0, new Vector4(1, 1, 1, draw.Fade)));
        bool glare = Value("Glare") == 1 && !draw.NoGlare;
        pixel[8].Write((0, new Vector4(0, 0, 0, BitConverter.Int32BitsToSingle(glare ? 1 : 0))));
        SetAlphaTest(material);
        if (Texture(draw, 1) is { } next) second = next;

        bool back = Value("BackFace") > 0, both = Value("TwoSidedRender") > 0;
        foreach (byte side in back && both ? new byte[] { 2, 1 } : [back ? (byte)0 : (byte)1])
        {
            var command = new DrawCommand { Program = program, World = draw.World, Vertices = vertices, Indices = [.. draw.Piece.Indices.Select(i => (int)i)], Glare = glare };
            Finish(command, material, first);
            command.DepthTest = Value("ZTestMask") != 1;
            command.DepthWrite = Value("ZWriteMask") != 1;
            command.Cull = (byte)(side == 0 || flipped ? side : 3 - side);
            commands.Add(command);
        }

        float Value(string name) => material.Parameters.GetValueOrDefault(name);
        Vector4 Values(string name, string components, float missing = 0) => Read(material, name, components, missing);
    }

    void Add(BatchDraw draw, Matrix4x4 viewProjection, Matrix4x4 view, bool flipped)
    {
        MaterialBank.Material material = draw.Material;
        if (!programs.TryGetValue(material.Shader, out int program) || !textures.TryGetValue($"{draw.TextureBank}|{draw.Texture?[1] ?? -1}", out int texture)) return;
        SetCamera(viewProjection, view);
        vertex[3].Write([(0x10, new Vector4(Parameter(material, "TexScrl0U"), Parameter(material, "TexScrl0V"), draw.SecondScroll?.X ?? Parameter(material, "TexScrl1U"), draw.SecondScroll?.Y ?? Parameter(material, "TexScrl1V"))), .. Shared(material)]);
        vertex[8].Write((0x20, new Vector4(Parameter(material, "VsFlag0"), 0, 0, 0)));
        pixel[2].Write((0x210, Read(material, "MatScale0", "XYZW", 1)));
        bool soft = material.Shader.StartsWith("SoftParticle", StringComparison.Ordinal);
        if (soft) pixel[4].Write((0xd0, Vector4.One), (0x100, new Vector4(1, 0, 1000000, 1)));
        else pixel[4].Write((0xd0, Vector4.One));
        bool glare = Parameter(material, "Glare") == 1 && !draw.NoGlare;
        pixel[8].Write((0, new Vector4(0, 0, 0, BitConverter.Int32BitsToSingle(glare ? 1 : 0))));
        SetAlphaTest(material);

        var command = new DrawCommand
        {
            Program = program, World = Matrix4x4.Identity, Glare = glare,
            Vertices = [.. draw.Vertices.SelectMany(v => new[] { v.Position.X, v.Position.Y, v.Position.Z, v.Normal.X, v.Normal.Y, v.Normal.Z, 0, 0, 0, v.Uv.X, v.Uv.Y, v.Color.X, v.Color.Y, v.Color.Z, v.Color.W, v.Uv.X, v.Uv.Y })]
        };
        Finish(command, material, (texture, draw.Texture is { } t ? Sampler(t[6], t[7], t[4], t[5]) : Sampler(0, 0, 0, 0)));
        if (soft) command.Textures[DepthSlot] = DrawCommand.DepthTexture;
        command.DepthTest = Parameter(material, "ZTestMask") != 1;
        command.DepthWrite = Parameter(material, "ZWriteMask") != 1;
        command.Cull = (byte)(Parameter(material, "BackFace") > 0 && !(Parameter(material, "TwoSidedRender") > 0) ? 0 : flipped ? 1 : 2);
        commands.Add(command);
    }

    void SetCamera(Matrix4x4 projection, Matrix4x4 view)
    {
        (projection, view) = (Matrix4x4.Transpose(projection), Matrix4x4.Transpose(view));
        vertex[0].Write([.. Enumerable.Range(0, 4).Select(i => (i * 16, Row(projection, i))), .. Enumerable.Range(0, 3).Select(i => (0x200 + i * 16, Row(view, i)))]);
        static Vector4 Row(Matrix4x4 m, int i) => new(m[i, 0], m[i, 1], m[i, 2], m[i, 3]);
    }

    /// <summary>What models, trails and particles all put in vertex block 3.</summary>
    static (int, Vector4)[] Shared(MaterialBank.Material material)
    {
        float power = material.Parameters.GetValueOrDefault("IncidencePower");
        return [(0xd0, Read(material, "MatScale0", "XYZW", 1)),
            (0x120, new Vector4(power, material.Parameters.GetValueOrDefault("IncidenceAlphaBias"), material.Shader.StartsWith("T1_VFX_TRC_I", StringComparison.Ordinal) ? power : 0, 0)),
            (0x150, Read(material, "GlareCol", "RGBA"))];
    }

    void SetAlphaTest(MaterialBank.Material material) => pixel[1].Write((0, new Vector4(Math.Max(0, material.Parameters.GetValueOrDefault("AlphaTest")) / 255, 0, 0, 0)));

    /// <summary>What every command takes from the state at this moment.</summary>
    void Finish(DrawCommand command, MaterialBank.Material material, (int Texture, int Sampler) first)
    {
        for (int i = 0; i < DrawCommand.Slots; i++) (command.VertexConstants[i], command.PixelConstants[i]) = (vertex[i].Snapshot(), pixel[i].Snapshot());
        (command.Textures[0], command.Samplers[0]) = first;
        (command.Textures[1], command.Samplers[1]) = second;
        if (usesScene) (command.Textures[SceneSlot], command.Samplers[SceneSlot]) = (DrawCommand.SceneTexture, SceneSampler);
        command.Blend = (int)material.Parameters.GetValueOrDefault("AlphaBlendType") is >= 0 and <= 2 and var blend ? (byte)blend : (byte)3;
        command.LowResolution = material.Parameters.GetValueOrDefault("LowRez") == 1 || material.Parameters.GetValueOrDefault("LowRezSmoke") == 1;
    }

    /// <summary>The number of a texture and how it is sampled, or null when it is missing.</summary>
    (int Texture, int Sampler)? Texture(ModelDraw draw, int slot)
    {
        if (slot >= draw.Textures.Length || draw.TextureBank is null || !textures.TryGetValue($"{draw.TextureBank}|{draw.Textures[slot].Raw[1]}", out int texture)) return null;
        byte wrap = draw.Textures[slot].Raw[2], filter = draw.Textures[slot].Raw[3];
        return (texture, Sampler(wrap & 15, wrap >> 4, filter & 15, filter >> 4));
    }

    static int Sampler(int u, int v, int minify, int magnify)
    {
        int filters = (minify, magnify) switch { (1, 1) => 0, (1, 2) => 0x40, (2, 1) => 0x10, _ => 0x50 };
        return Wrap(u) | Wrap(v) << 2 | filters;
        static int Wrap(int mode) => mode is 1 or 2 ? mode : 0;
    }

    /// <summary>The vertices in the layout of the programs, moved by the bones when the mesh has weights.</summary>
    static float[] Vertices(Model.Mesh mesh, Matrix4x4[]? bones)
    {
        var all = new float[mesh.Vertices.Length * VertexSize];
        for (int i = 0; i < mesh.Vertices.Length; i++)
        {
            Model.Vertex v = mesh.Vertices[i];
            Vector3 position = v.Position, normal = v.Normal, tangent = v.Tangent;
            if (bones is not null)
            {
                position = normal = tangent = default;
                for (int k = 0; k < 4; k++)
                {
                    if (v.Weights[k] == 0) continue;
                    Matrix4x4 bone = bones[Math.Min((int)(v.Bones >> k * 8 & 255), MostBones - 1)];
                    position += Vector3.Transform(v.Position, bone) * v.Weights[k];
                    normal += Vector3.TransformNormal(v.Normal, bone) * v.Weights[k];
                    tangent += Vector3.TransformNormal(v.Tangent, bone) * v.Weights[k];
                }
            }
            Vector2 uv2 = mesh.HasSecondUv ? v.Uv2 : v.Uv;
            Vector4 color = mesh.HasColor ? new Vector4(v.Color & 255, v.Color >> 8 & 255, v.Color >> 16 & 255, v.Color >> 24) / 255 : default;
            float[] numbers = [position.X, position.Y, position.Z, normal.X, normal.Y, normal.Z, tangent.X, tangent.Y, tangent.Z, v.Uv.X, v.Uv.Y, color.X, color.Y, color.Z, color.W, uv2.X, uv2.Y];
            numbers.CopyTo(all, i * VertexSize);
        }
        return all;
    }

    /// <summary>LowRezSmoke comes last and LowRez before it.</summary>
    static int Layer(MaterialBank.Material material) => material.Parameters.GetValueOrDefault("LowRezSmoke") > 0 ? 2 : material.Parameters.GetValueOrDefault("LowRez") > 0 ? 1 : 0;

    /// <summary>Solid first, then with holes, then the blended ones.</summary>
    static int Group(MaterialBank.Material material) => (int)material.Parameters.GetValueOrDefault("AlphaBlend") == 1
        ? (int)material.Parameters.GetValueOrDefault("AlphaBlendType") switch { 1 => 7, 2 => 8, _ => Refracting }
        : material.Parameters.GetValueOrDefault("AlphaTest") > 0 ? 4 : 0;

    static float Depth(ModelDraw draw, Matrix4x4 view)
    {
        bool sorted = draw.Material.Parameters.GetValueOrDefault("AlphaSortMask") > 0;
        Vector3 at = sorted ? draw.World.Translation : Vector3.Transform(new Vector3(draw.Piece.Center), draw.World);
        float depth = view.M13 * at.X + view.M23 * at.Y + at.Z * view.M33 + view.M43;
        return sorted || Group(draw.Material) == Refracting ? -depth : depth;
    }

    static float Depth(BatchDraw draw, Matrix4x4 view)
    {
        bool sorted = Parameter(draw.Material, "AlphaSortMask") > 0, trail = draw.Kind == BatchKind.Trail;
        int group = Group(draw.Material);
        bool average = group == Refracting && (int)Parameter(draw.Material, "AlphaBlendType") == 0;
        if (trail ? !average && !sorted : sorted) return float.NegativeInfinity;
        float depth = view.M43;
        if (average || trail)
        {
            Vector3 at = draw.Vertices.Aggregate(Vector3.Zero, (sum, v) => sum + v.Position) / draw.Vertices.Count;
            depth = view.M13 * at.X + view.M23 * at.Y + at.Z * view.M33 + view.M43;
        }
        return sorted || group == Refracting ? -depth : depth;
    }

    static float Parameter(MaterialBank.Material material, string name) => material.Parameters.GetValueOrDefault(name);

    /// <summary>Programs that show the scene behind them.</summary>
    static bool Refracts(string shader) => shader.Contains("REFRACT", StringComparison.OrdinalIgnoreCase) || shader.EndsWith("_RI", StringComparison.Ordinal);

    static Vector4 Read(MaterialBank.Material material, string name, string components, float missing = 0)
    {
        Vector4 value = default;
        for (int i = 0; i < 4; i++) value[i] = material.Parameters.GetValueOrDefault(name + components[i], missing);
        return value;
    }

    static Dictionary<string, int> Index(List<string> names) => names.Select((name, i) => (name, i)).ToDictionary(n => n.name, n => n.i, StringComparer.OrdinalIgnoreCase);

    /// <summary>One block of constants. Commands share a copy until the block changes.</summary>
    sealed class Constants(int size)
    {
        readonly float[] values = new float[size / 4];
        float[]? copy;

        public float Get(int at) => values[at / 4];
        /// <summary>Sets some values and clears the rest of the block.</summary>
        public void Write(params (int At, Vector4 Value)[] parts)
        {
            Array.Clear(values);
            foreach (var (at, value) in parts) value.CopyTo(values, at / 4);
            copy = null;
        }
        public float[]? Snapshot() => size == 0 ? null : copy ??= [.. values];
    }
}
