using System.Numerics;
using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;
using System.Text;

/// <summary>The C interface of rb2effects.h. No exception leaves it: a call that fails gives its "nothing" value and xv2fx_last_error tells why.</summary>
public static unsafe class Exports
{
    const int NameSize = 32, MostLevels = 16;
    static readonly Dictionary<nint, object> open = [];
    static nint next = 1;
    static string lastError = "";

    /// <summary>Everything the caller gets a pointer to is pinned, and stays valid until the pack is closed.</summary>
    sealed class OpenPack(Xv2Pack pack)
    {
        public Xv2Pack Pack => pack;
        public (byte[] Vertex, byte[] Pixel)[] Programs { get; } = [.. pack.Programs.Select(p => (Pin(pack.Files[$"program/{p}.vs"].Span), Pin(pack.Files[$"program/{p}.ps"].Span)))];
        public DdsTexture?[] Textures { get; } = [.. pack.Textures.Select(t => DdsTexture.Read(pack.Files["texture/" + t].Span) is { } dds ? dds with { Levels = [.. dds.Levels.Select(l => Pin(l))] } : null)];

        static byte[] Pin(ReadOnlySpan<byte> data)
        {
            byte[] copy = GC.AllocateUninitializedArray<byte>(data.Length, pinned: true);
            data.CopyTo(copy);
            return copy;
        }
    }

    sealed class Run(Xv2Pack pack, int seed)
    {
        readonly Renderer renderer = new(pack);
        float[] data = [];
        public EffectRun Effects { get; } = new(pack, seed);
        public Command[] Commands { get; private set; } = [];

        /// <summary>The pointers in the commands stay valid until the next draw.</summary>
        public int Draw(Matrix4x4 viewProjection, Matrix4x4 view, Vector3? camera)
        {
            Commands = [];
            renderer.Draw(Effects, viewProjection, view, camera);
            int size = renderer.Commands.Sum(c => c.Vertices.Length + c.Indices.Length + c.VertexConstants.Concat(c.PixelConstants).Sum(b => b?.Length ?? 0)), at = 0;
            if (size > data.Length) data = GC.AllocateUninitializedArray<float>(size * 2, pinned: true);
            Commands = [.. renderer.Commands.Select(Convert)];
            return Commands.Length;

            Command Convert(DrawCommand c)
            {
                var to = new Command { Program = c.Program, World = c.World, Vertices = Store(c.Vertices), VertexCount = c.Vertices.Length / 17, Indices = Store(MemoryMarshal.Cast<int, float>(c.Indices)), IndexCount = c.Indices.Length };
                for (int i = 0; i < DrawCommand.Slots; i++)
                {
                    (to.VertexConstants[i], to.VertexSizes[i]) = (Store(c.VertexConstants[i]), (c.VertexConstants[i]?.Length ?? 0) * sizeof(float));
                    (to.PixelConstants[i], to.PixelSizes[i]) = (Store(c.PixelConstants[i]), (c.PixelConstants[i]?.Length ?? 0) * sizeof(float));
                }
                for (int i = 0; i < DrawCommand.TextureSlots; i++) (to.Textures[i], to.Samplers[i]) = (c.Textures[i], c.Samplers[i]);
                (to.Blend, to.Cull, to.DepthTest, to.DepthWrite, to.Glare, to.LowResolution) = (c.Blend, c.Cull, Bit(c.DepthTest), Bit(c.DepthWrite), Bit(c.Glare), Bit(c.LowResolution));
                return to;
            }
            nint Store(ReadOnlySpan<float> from)
            {
                if (from.IsEmpty) return 0;
                from.CopyTo(data.AsSpan(at));
                at += from.Length;
                return (nint)Unsafe.AsPointer(ref data[at - from.Length]);
            }
            static byte Bit(bool value) => value ? (byte)1 : (byte)0;
        }
    }

    [StructLayout(LayoutKind.Sequential)]
    public struct Actor
    {
        public fixed byte Name[NameSize];
        public Matrix4x4 Transform;
    }

    /// <summary>Xv2FxCommand. The pointers are 8 bytes, as in the 64-bit original.</summary>
    [StructLayout(LayoutKind.Sequential, Size = 0x1D0)]
    public struct Command
    {
        public int Program;
        public Matrix4x4 World;
        public fixed long VertexConstants[DrawCommand.Slots];
        public fixed int VertexSizes[DrawCommand.Slots];
        public fixed long PixelConstants[DrawCommand.Slots];
        public fixed int PixelSizes[DrawCommand.Slots];
        public fixed int Textures[DrawCommand.TextureSlots];
        public fixed int Samplers[DrawCommand.TextureSlots];
        public long Vertices;
        public int VertexCount;
        public long Indices;
        public int IndexCount;
        public byte Blend, Cull, DepthTest, DepthWrite, Glare, LowResolution;
    }

    [UnmanagedCallersOnly(EntryPoint = "xv2fx_open")]
    public static nint Open(byte* path) => Open(() => File.ReadAllBytes(Marshal.PtrToStringUTF8((nint)path) ?? throw new ArgumentException("no path")));

    [UnmanagedCallersOnly(EntryPoint = "xv2fx_open_data")]
    public static nint OpenData(byte* data, int size) => Open(() => new ReadOnlySpan<byte>(data, size).ToArray());

    static nint Open(Func<byte[]> read) => Try<nint>(() =>
    {
        Xv2Pack pack = Xv2Pack.Read(read());
        nint handle = Add(new OpenPack(pack));
        // Files inside the pack that cannot be read are left out; the pack still opens.
        string[] problems = [.. pack.Script.Notes, .. pack.Problems()];
        if (problems.Length > 0) lastError = "pack opened with problems: " + string.Join("; ", problems);
        return handle;
    }, 0);

    [UnmanagedCallersOnly(EntryPoint = "xv2fx_close")]
    public static void Close(nint pack) => Remove(pack);

    [UnmanagedCallersOnly(EntryPoint = "xv2fx_program_count")]
    public static int ProgramCount(nint pack) => Get<OpenPack>(pack)?.Programs.Length ?? -1;

    [UnmanagedCallersOnly(EntryPoint = "xv2fx_program")]
    public static int Program(nint pack, int index, byte** vertex, int* vertexSize, byte** pixel, int* pixelSize)
    {
        if (Get<OpenPack>(pack) is not { } p || (uint)index >= p.Programs.Length) return 0;
        var (v, x) = p.Programs[index];
        if (vertex != null) *vertex = Address(v);
        if (vertexSize != null) *vertexSize = v.Length;
        if (pixel != null) *pixel = Address(x);
        if (pixelSize != null) *pixelSize = x.Length;
        return 1;
    }

    [UnmanagedCallersOnly(EntryPoint = "xv2fx_texture_count")]
    public static int TextureCount(nint pack) => Get<OpenPack>(pack)?.Textures.Length ?? -1;

    [UnmanagedCallersOnly(EntryPoint = "xv2fx_texture")]
    public static int Texture(nint pack, int index, int* format, int* width, int* height, int* count, byte** levels, int* sizes)
    {
        if (Get<OpenPack>(pack) is not { } p || (uint)index >= p.Textures.Length || p.Textures[index] is not { } t) return 0;
        if (format != null) *format = t.Format;
        if (width != null) *width = t.Width;
        if (height != null) *height = t.Height;
        if (count != null) *count = t.Levels.Count;
        for (int i = 0; i < Math.Min(t.Levels.Count, MostLevels); i++)
        {
            if (levels != null) levels[i] = Address(t.Levels[i]);
            if (sizes != null) sizes[i] = t.Levels[i].Length;
        }
        return 1;
    }

    [UnmanagedCallersOnly(EntryPoint = "xv2fx_start")]
    public static nint Start(nint pack, int seed) => Try<nint>(() => Get<OpenPack>(pack) is { } p ? Add(new Run(p.Pack, seed)) : 0, 0);

    [UnmanagedCallersOnly(EntryPoint = "xv2fx_stop")]
    public static void Stop(nint run) => Remove(run);

    [UnmanagedCallersOnly(EntryPoint = "xv2fx_event")]
    public static void Event(nint run, int bit) => Try(() => { Get<Run>(run)?.Effects.Event(bit); return 0; }, 0);

    [UnmanagedCallersOnly(EntryPoint = "xv2fx_step")]
    public static void Step(nint run, float frames, Actor* actors, int count, Matrix4x4* place, Vector3* target) => Try(() =>
    {
        if (Get<Run>(run)?.Effects is not { } effects) return 0;
        effects.Bones.Bones.Clear();
        for (int i = 0; actors != null && i < count; i++) effects.Bones.Bones[Encoding.Latin1.GetString(actors[i].Name, NameSize).Split('\0')[0]] = actors[i].Transform;
        effects.Bones.Base = place != null ? *place : Matrix4x4.Identity;
        effects.Step(frames, target != null ? *target : default);
        return 0;
    }, 0);

    [UnmanagedCallersOnly(EntryPoint = "xv2fx_draw")]
    public static int Draw(nint run, Matrix4x4* viewProjection, Matrix4x4* view, Vector3* camera) =>
        Try(() => viewProjection == null || view == null ? -1 : Get<Run>(run)?.Draw(*viewProjection, *view, camera != null ? *camera : null) ?? -1, -1);

    [UnmanagedCallersOnly(EntryPoint = "xv2fx_command")]
    public static int GetCommand(nint run, int index, Command* to)
    {
        if (to == null || Get<Run>(run) is not { } r || (uint)index >= r.Commands.Length) return 0;
        *to = r.Commands[index];
        return 1;
    }

    [UnmanagedCallersOnly(EntryPoint = "xv2fx_last_error")]
    public static int LastError(byte* buffer, int capacity) => Write(lastError, buffer, capacity);

    [UnmanagedCallersOnly(EntryPoint = "xv2fx_run_info")]
    public static int RunInfo(nint run, byte* buffer, int capacity) => Try(() => Get<Run>(run) is { } r ? Write(r.Effects.Info, buffer, capacity) : -1, -1);

    static T Try<T>(Func<T> action, T failed)
    {
        try { return action(); }
        catch (Exception e) { lastError = $"{e.GetType().Name}: {e.Message}"; return failed; }
    }

    static nint Add(object item) { lock (open) { open.Add(next, item); return next++; } }
    static void Remove(nint handle) { lock (open) open.Remove(handle); }
    static T? Get<T>(nint handle) where T : class { lock (open) return open.GetValueOrDefault(handle) as T; }
    static byte* Address(byte[] pinned) => pinned.Length == 0 ? null : (byte*)Unsafe.AsPointer(ref pinned[0]);

    /// <summary>Gives the full length, also when the text is cut to fit.</summary>
    static int Write(string text, byte* buffer, int capacity)
    {
        byte[] bytes = Encoding.UTF8.GetBytes(text);
        if (buffer == null || capacity <= 0) return bytes.Length;
        int length = Math.Min(bytes.Length, capacity - 1);
        bytes.AsSpan(0, length).CopyTo(new Span<byte>(buffer, length));
        buffer[length] = 0;
        return bytes.Length;
    }
}
