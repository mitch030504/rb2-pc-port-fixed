using System.Buffers.Binary;
using System.Numerics;

/// <summary>Ribbons that follow bones. Every ribbon of the .etr adds a cross-section of itself at a fixed interval, and each one has its own lifetime.</summary>
public sealed class TrailPart : EffectPart
{
    /// <summary>Bits at 0x60 of a trail in the .etr. The DLL uses more of them for drawing.</summary>
    [Flags] enum Flag { FaceCamera = 1, OneColor = 4, NewWhileGrowing = 0x200, OldAfterwards = 0x10000, Permanent = 0x60000 }

    /// <summary>A cross-section of the ribbon. Age goes from 0 to 1. The newest one of an endless trail is Live: it is replaced as time goes on.</summary>
    public sealed class Point
    {
        public float Time { get; init; }
        public float End { get; set; }
        public float Age { get; init; }
        public bool Live { get; init; }
        public Matrix4x4 Matrix { get; init; }
        /// <summary>Red, green, blue and alpha from the lowest byte up.</summary>
        public uint Color { get; init; }
        public uint SecondColor { get; init; }
    }

    public sealed class Ribbon(TrailFile.Trail trail)
    {
        internal TrailFile.Trail Trail => trail;
        internal int Delay => U16(0x5a);
        /// <summary>Frames for which the trail grows. Below zero it never stops.</summary>
        internal int Growth => (short)U16(0x5e);
        internal int Life => U16(0xa0);
        internal float Interval => trail.Head[0x5d] == 0 ? 1 : MathF.Max(trail.Head[0x5d] / 10f, 0.1f);
        internal int Material => U16(0x6c);
        internal int Flags => BinaryPrimitives.ReadInt32LittleEndian(trail.Head.AsSpan(0x60));
        internal float Next;
        internal Matrix4x4? Fixed;
        internal Matrix4x4 Matrix;
        internal bool Ending;
        internal float FadeStart, FadeEnd;

        public List<Point> Points { get; } = [];
        /// <summary>How far each of the two textures has scrolled, or null when it does not.</summary>
        public Vector2?[] Scroll { get; } = new Vector2?[2];
        /// <summary>Time of the last frame in which it was drawn, or -1.</summary>
        public float LastTime { get; internal set; } = -1;

        internal void Clear()
        {
            Points.Clear();
            Array.Clear(Scroll);
            (Next, Fixed, Ending, FadeStart, FadeEnd, LastTime) = (0, null, false, 0, 0, -1);
        }

        int U16(int at) => BinaryPrimitives.ReadUInt16LittleEndian(trail.Head.AsSpan(at));
    }

    const int MostPoints = 512, SectionsGrowing = 0x180, SectionsEnding = 0x60, NoTexture = 255;
    const float SameTime = 0.001f;
    static readonly MaterialBank.Material noMaterial = new("", []);
    readonly TrailFile file;
    readonly Func<int, MaterialBank.Material?> material;
    readonly string? textureBank;

    public TrailPart(EffectList.Part part, IBones bones, Matrix4x4 start, int seed, TrailFile file, Func<int, MaterialBank.Material?> material, string? textureBank) : base(part, bones, start, seed)
    {
        (this.file, this.material, this.textureBank) = (file, material, textureBank);
        Ribbons = [.. file.Trails.Select(t => new Ribbon(t))];
    }

    public IReadOnlyList<Ribbon> Ribbons { get; }
    protected override bool CanRelease => true;

    protected override void Play(IBones bones)
    {
        foreach (Ribbon ribbon in Ribbons) Scroll(ribbon);
        Extend(bones);
        Time++;
    }

    public override void MoveTo(Matrix4x4 start, IBones bones)
    {
        base.MoveTo(start, bones);
        if (Started && !Finished) Extend(bones);
    }

    void Extend(IBones bones)
    {
        bool waiting = false, growing = false, visible = false;
        foreach (Ribbon ribbon in Ribbons)
        {
            float time = Time - ribbon.Delay;
            if (time < 0) { waiting |= !Releasing; ribbon.LastTime = -1; continue; }
            bool grows = Endless(ribbon) || time <= (ribbon.Growth == 0 ? ribbon.Life : ribbon.Growth), fades = !grows && ribbon.Growth != 0 && time <= ribbon.Growth + ribbon.Life;
            ribbon.Matrix = Place(ribbon, bones);
            if (!Releasing && grows) { Grow(ribbon, time); growing = true; }
            else if (Releasing ? ribbon.Ending : fades) End(ribbon, time);
            Expire(ribbon, time);
            ribbon.LastTime = Time;
            if (ribbon.Points.Count == 0) continue;
            visible = true;
        }
        if (!waiting && !growing && !visible && (Releasing || Time > Ribbons.Max(Length)))
        {
            if (Releasing || StopMode != 0) Finished = true;
            else { foreach (Ribbon ribbon in Ribbons) ribbon.Clear(); Time = 0; }
        }
    }

    public override void Stop()
    {
        if (StopMode == StopNow)
        {
            foreach (Ribbon ribbon in Ribbons) ribbon.Clear();
            Finished = true;
            return;
        }
        Releasing = true;
        foreach (Ribbon ribbon in Ribbons)
        {
            float time = Time - ribbon.Delay;
            if (StopMode == StopAfterLoop) { End(ribbon, time); continue; }
            ribbon.Ending = false;
            (ribbon.FadeStart, ribbon.FadeEnd) = (0, 0);
            foreach (Point point in ribbon.Points) point.End = MathF.Min(point.End, Math.Max(1, ribbon.Life) + time);
        }
    }

    bool OnStart(Ribbon ribbon) => IsStart(ribbon.Trail.Bone) || string.IsNullOrWhiteSpace(ribbon.Trail.Bone) && Detached;
    bool Endless(Ribbon ribbon) => Detached || OnStart(ribbon) || ribbon.Growth < 0;
    static float Length(Ribbon ribbon) => ribbon.Growth < 0 ? int.MaxValue : ribbon.Life + ribbon.Growth + ribbon.Delay;

    void Scroll(Ribbon ribbon)
    {
        for (int i = 0; i < ribbon.Scroll.Length; i++)
        {
            int index = i < ribbon.Trail.Textures.Count ? ribbon.Trail.Textures[i] : -1;
            if (index < 0 || index >= file.Textures.Count || file.Textures[index] is not { Type: 1 } texture) { ribbon.Scroll[i] = null; continue; }
            Vector2 from = ribbon.Scroll[i] ?? new Vector2(Start("U"), Start("V"));
            ribbon.Scroll[i] = from + new Vector2(texture.ScrollU, texture.ScrollV);
            float Start(string axis) => material(ribbon.Material)?.Parameters.GetValueOrDefault($"TexScrl{i}{axis}") ?? 0;
        }
    }

    /// <summary>A trail follows its own bone, stretches from there to a second bone, or uses the place of the part.</summary>
    Matrix4x4 Place(Ribbon ribbon, IBones bones)
    {
        string bone = ribbon.Trail.Bone, second = ribbon.Trail.SecondBone;
        Matrix4x4 place = Matrix, found;
        if (OnStart(ribbon)) place = StartMatrix;
        else if (string.IsNullOrWhiteSpace(bone)) { if (PartBone is { } own && bones.TryGet(own, out found)) place = found; }
        else if (bones.TryGet(bone, out found))
        {
            if (string.IsNullOrWhiteSpace(second)) place = found;
            else if (bones.TryGet(second, out Matrix4x4 to)) place = Between(found, to.Translation);
        }
        return FollowsPosition || Detached || OnStart(ribbon) ? place : ribbon.Fixed ??= place;
    }

    static Matrix4x4 Between(Matrix4x4 from, Vector3 to)
    {
        const float Tiny = 1e-6f, SameDirection = 0.98f;
        Vector3 y = to - from.Translation;
        if (y.LengthSquared() < Tiny) return from;
        y = Vector3.Normalize(y);
        Vector3 x = Vector3.Normalize(Vector3.Cross(Math.Abs(Vector3.Dot(y, Vector3.UnitZ)) > SameDirection ? Vector3.UnitX : Vector3.UnitZ, y)), z = Vector3.Normalize(Vector3.Cross(x, y));
        return new Matrix4x4(x.X, x.Y, x.Z, 0, y.X, y.Y, y.Z, 0, z.X, z.Y, z.Z, 0, from.M41, from.M42, from.M43, 1);
    }

    void Grow(Ribbon ribbon, float time)
    {
        float interval = ribbon.Interval;
        List<Point> points = ribbon.Points;
        bool endless = Endless(ribbon);
        if (ribbon.Growth == 0)
        {
            if (points.Count > 0) return;
            points.Add(Sample(ribbon, 0));
            points.Add(Sample(ribbon, ribbon.Next = interval));
            return;
        }
        float limit = endless ? time : ribbon.Growth;
        if (points.Count == 0)
        {
            points.Add(Sample(ribbon, 0));
            if (endless || interval <= limit) points.Add(Sample(ribbon, interval, endless));
            ribbon.Next = interval;
        }
        for (; ribbon.Next <= time && ribbon.Next <= limit; ribbon.Next += interval)
        {
            if (points is [.., { Live: true } last] && Math.Abs(last.Time - ribbon.Next) < SameTime) points.RemoveAt(points.Count - 1);
            points.Add(Sample(ribbon, ribbon.Next));
        }
        if (points.Count > MostPoints) points.RemoveRange(0, points.Count - MostPoints);
    }

    /// <summary>The ribbons to draw. view is the view matrix.</summary>
    public IEnumerable<BatchDraw> Draw(Vector3 camera, Matrix4x4 view)
    {
        if (Finished || Visibility(camera) == 0) yield break;
        foreach (Ribbon ribbon in Ribbons)
        {
            if (ribbon.LastTime < 0 || ribbon.Points.Count == 0) continue;
            bool faces = (ribbon.Flags & (int)Flag.FaceCamera) != 0;
            float time = (faces ? Time : ribbon.LastTime) - ribbon.Delay;
            List<Point> points = WithTip(ribbon, time);
            if (points.Count < 2) continue;

            TrailFile.Trail trail = ribbon.Trail;
            float width = MathF.Max(1e-4f, Value(ribbon, 0x98, time)[0]);
            (uint, uint)? colors = ribbon.Ending ? Colors(ribbon, time) : null;
            Matrix4x4 offset = Offset(trail);
            List<TrailShape.Section> sections = [.. points.Select((p, i) => new TrailShape.Section(offset * p.Matrix, width,
                !Endless(ribbon) && ribbon.Growth > 0 ? Math.Clamp(p.Time / ribbon.Growth, 0, 1) : i / (float)(points.Count - 1), p.Age, colors?.Item1 ?? p.Color, colors?.Item2 ?? p.SecondColor))];
            float shrink = ribbon.Ending ? Math.Clamp((time - ribbon.FadeStart) / MathF.Max(1, ribbon.FadeEnd - ribbon.FadeStart), 0, 1) : 0;
            List<BatchVertex> vertices = TrailShape.Build(trail.Shape, sections, trail.Points, shrink, ribbon.Ending ? SectionsEnding : SectionsGrowing,
                faces ? new Vector3(view.M31, view.M32, view.M33) : null, ribbon.Scroll[0] ?? default);
            if (vertices.Count == 0) continue;
            byte[]? texture = trail.Textures is [>= 0 and var index, ..] && index < file.Textures.Count ? file.Textures[index].Raw : null;
            yield return new BatchDraw(material(ribbon.Material) ?? noMaterial, BatchKind.Trail, textureBank, texture is { } t && t[1] != NoTexture ? t : null, vertices, ribbon.Scroll[1], NoGlare);
        }
    }

    /// <summary>The points and, while the trail grows, one at this very moment.</summary>
    List<Point> WithTip(Ribbon ribbon, float time)
    {
        List<Point> points = [.. ribbon.Points];
        bool grows = (ribbon.Flags & (int)Flag.Permanent) == 0 && !ribbon.Ending && time >= 0 && (Endless(ribbon) || time <= (ribbon.Growth == 0 ? ribbon.Life : ribbon.Growth));
        if (!grows) return points;
        Point last = points[^1];
        if (last.Live && points.Count > 1 && points[^2].Time < time && time < last.Time) points.RemoveAt(points.Count - 1);
        else if (time < last.Time || points.Count > 1 && !(last.Time + SameTime < time)) return points;
        points.Add(Sample(ribbon, time));
        return points;
    }

    static Matrix4x4 Offset(TrailFile.Trail trail)
    {
        return Matrix4x4.CreateRotationZ(Angle(0x54)) * Matrix4x4.CreateRotationY(Angle(0x50)) * Matrix4x4.CreateRotationX(Angle(0x4c)) * Matrix4x4.CreateTranslation(F32(0x40), F32(0x44), F32(0x48) + F32(0x68));
        float F32(int at) => BinaryPrimitives.ReadSingleLittleEndian(trail.Head.AsSpan(at));
        float Angle(int at) => (float)((float)(F32(at) * (180 / Math.PI)) * (Math.PI / 180));
    }

    (uint First, uint Second) Colors(Ribbon ribbon, float time)
    {
        uint color = Color(0x78, 0x84);
        return (color, (ribbon.Flags & (int)Flag.OneColor) != 0 ? color : Color(0x88, 0x94));

        uint Color(int rgb, int alpha)
        {
            float[] c = [.. Value(ribbon, rgb, time), .. Value(ribbon, alpha, time)];
            return (uint)c.Select((v, i) => Math.Clamp((int)(v * 255), 0, 255) << i * 8).Aggregate((a, b) => a | b);
        }
    }

    Point Sample(Ribbon ribbon, float time, bool live = false)
    {
        bool endless = Endless(ribbon);
        float end = endless && (ribbon.Flags & (int)Flag.Permanent) != 0 ? float.MaxValue
            : endless ? MathF.Max(MathF.Max(1, ribbon.Life), ribbon.Interval) + (live ? 0 : time)
            : ribbon.Life + time;
        (uint color, uint second) = Colors(ribbon, time);
        return new Point
        {
            Time = time, End = live ? MathF.Max(end, time) : end, Age = Age(), Live = live, Matrix = ribbon.Matrix,
            Color = color, SecondColor = second
        };

        float Age()
        {
            int growth = ribbon.Growth;
            if ((ribbon.Flags & (int)Flag.NewWhileGrowing) != 0 && growth > 0 && time <= growth) return 0;
            if ((ribbon.Flags & (int)Flag.OldAfterwards) != 0 && growth >= 0 && time > growth) return 1;
            return Math.Clamp(time / Math.Max(1, ribbon.Life + Math.Max(0, growth)), 0, 1);
        }
    }

    /// <summary>A colour or width of the trail. When the script may end the effect early, its animation waits on frame 1 until then.</summary>
    float[] Value(Ribbon ribbon, int offset, float time)
    {
        AnimatedValue value = ribbon.Trail.Values[offset].Value;
        if (value.Length > 0 && StopMode == StopAfterLoop)
            time = ribbon.Ending ? MathF.Max(time - ribbon.FadeStart, 0) + 1
                : ribbon.Growth >= 0 && time > Math.Max(1, ribbon.Growth) ? MathF.Max(1, time - Math.Max(1, ribbon.Growth) + 1)
                : MathF.Min(time, 1);
        return value.At(time);
    }

    void End(Ribbon ribbon, float time)
    {
        if (ribbon.Ending && ribbon.FadeEnd > 0) return;
        ribbon.Ending = true;
        if (ribbon.Points.Count == 0) return;
        ribbon.FadeStart = time;
        ribbon.FadeEnd = time + ribbon.Trail.Values.Values.Select(v => v.Value.Length).Append(Math.Max(1, ribbon.Life)).Max();
    }

    static void Expire(Ribbon ribbon, float time)
    {
        if (!ribbon.Ending) ribbon.Points.RemoveAll(p => p.End < time);
        else if ((time - ribbon.FadeStart) / MathF.Max(1, ribbon.FadeEnd - ribbon.FadeStart) >= 1) ribbon.Points.Clear();
    }
}
