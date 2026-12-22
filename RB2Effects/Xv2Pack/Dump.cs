/// <summary>Prints parsed files in the form compare_with_dll.cpp uses, so the two can be diffed.</summary>
static class Dump
{
    public static IEnumerable<string> File(string path)
    {
        byte[] data = System.IO.File.ReadAllBytes(path);
        return Path.GetExtension(path) switch
        {
            ".emb" => TextureBank.Read(data).Select(e => $"{Text(e.Name)} {e.Data.Length}:{Fnv(e.Data)}"),
            ".emm" => MaterialBank.Read(data).Select(m => $"{Text(m.Key)} {Text(m.Value.Shader)}{string.Concat(m.Value.Parameters.Select(p => $" {Text(p.Key)}={BitConverter.SingleToInt32Bits(p.Value):x8}"))}"),
            ".ema" => Animations(AnimationBank.Read(data)),
            ".emo" => Models(Model.Read(data)),
            ".bsa" => Timeline(SkillTimeline.Read(data)),
            ".emp" => Particles(ParticleFile.Read(data)),
            ".etr" => Trails(TrailFile.Read(data)),
            ".json" => Script(EffectScript.Read(data)),
            _ => Effects(EffectList.Read(data))
        };
    }

    static IEnumerable<string> Effects(EffectList list)
    {
        yield return $"version {list.Version}";
        foreach (var c in list.Containers)
        {
            yield return $"container {c.Type}{string.Concat(c.SharedFiles.Select(f => " " + Text(f)))}";
            foreach (var a in c.Assets) yield return $"asset{string.Concat(a.Files.Select(f => " " + Text(f)))}";
        }
        foreach (var e in list.Effects)
        {
            yield return $"effect {e.Slot} {e.Id}";
            foreach (var p in e.Parts) yield return $"part {p.AssetIndex} {p.AssetType} {Text(p.Bone)}";
        }
    }

    static IEnumerable<string> Animations(AnimationBank bank)
    {
        yield return $"version {bank.Version} type {bank.Type}";
        if (bank.Skeleton is { } s) foreach (string line in Bones(s)) yield return line;
        foreach (var a in bank.Animations)
        {
            yield return $"animation {a.Slot} {Text(a.Name)}";
            foreach (var t in a.Tracks)
            {
                yield return $"track {Text(t.Target)}";
                foreach (var c in t.Curves) yield return $"curve {c.Parameter} {c.Component} {c.Flags >> 2:x2}{string.Concat(c.Keys.Select(k => $" {k.Time}:{Bits(k.Value)}:{k.Blend:x2}:{Bits(k.Tangent1)}:{Bits(k.Tangent2)}"))}";
            }
        }
    }

    static IEnumerable<string> Timeline(SkillTimeline timeline)
    {
        foreach (var e in timeline.Entries)
        {
            // The DLL keeps only the values below from the entry head; the other bytes are counts and offsets.
            yield return $"entry {e.Slot} next {e.NextOnImpact} {Hex(e.Head[..8])}{Hex(e.Head[16..34])}{Hex(e.Head[38..])}";
            foreach (var i in e.ImpactEffects) yield return $"impact {i.EepkKind} {i.SkillId} {i.EffectId} {Hex(i.Raw)}";
            foreach (byte[] x in e.Expiry) yield return $"expiry {Hex(x)}";
            foreach (var (type, items) in e.Items) foreach (var i in items) yield return $"item {type} {i.Start} {i.End} {Hex(i.Raw)}";
        }
    }

    static IEnumerable<string> Particles(ParticleFile file)
    {
        yield return $"version {file.Version}";
        foreach (string line in file.Textures.Select(Texture)) yield return line;
        foreach (string line in file.Nodes.SelectMany(Nodes)) yield return line;
    }

    static IEnumerable<string> Script(EffectScript s)
    {
        yield return $"script {Text(s.Skill)} {s.Id2} {s.Entry} {(s.FollowTarget ? 1 : 0)} {Bits(s.TimeScale)} {Text(s.SkillEepk)} {Text(s.CharaEepk)} {Text(s.SkillBsa)} {Text(s.CommonBsa)}";
        yield return $"anchors{string.Concat(s.Anchors.Select(a => $" {a.Bit}:{a.Frame}"))} eepks{string.Concat(s.Eepks.Select(e => " " + Text(e)))} notes{string.Concat(s.Notes.Select(n => " " + Text(n)))}";
        yield return $"common{string.Concat(s.CommonEepks.Select(e => $" {e.Key}={Text(e.Value)}"))} skeleton{string.Concat(s.Skeleton.Select(b => $" {Text(b.Bone)}:{b.Parent}"))}";
        foreach (var i in s.Items)
            yield return $"item {Text(i.Kind)} {i.Bit} {i.Delay} {i.Frame} {i.Index} {Text(i.Eepk)} {i.Effect} {Text(i.Bone)} {Text(i.FromBone)} {(i.Bac is null ? "none" : "x" + Hex(i.Bac))} {Text(i.Note)} {(i.Off ? 1 : 0)} {i.Start} {i.Duration} {i.Flags} {i.Skip} {i.Stop}{Join([i.Param, i.Size, i.Speed, i.Position.X, i.Position.Y, i.Position.Z, i.Move.X, i.Move.Y, i.Move.Z, i.Turn.X, i.Turn.Y, i.Turn.Z])}";
    }

    static IEnumerable<string> Trails(TrailFile file)
    {
        yield return $"version {file.Version}";
        foreach (string line in file.Textures.Select(Texture)) yield return line;
        foreach (var t in file.Trails)
        {
            yield return $"trail {Text(t.Bone)} {Text(t.SecondBone)} {Hex(t.Head[0x40..0x74])} {Hex(t.Head[0x78..0x98])} {Hex(t.Head[0x98..0xa2])} {Hex(t.Head[0xa8..0xaa])} textures {string.Join(",", t.Textures)}";
            yield return $"points{Join(t.Points.SelectMany(p => p))} shape {Bits(t.ShapeScale)}{Join(t.Shape.SelectMany(p => new[] { p.X, p.Y }))}";
            foreach (var c in t.Curves) yield return TrailCurve(c);
            foreach (var (at, a) in t.Values) yield return $"value {at:x} {a.Source} {Value(a.Value)}";
            foreach (var m in t.Modifiers)
            {
                yield return $"modifier {m.Kind} {m.Unknown}";
                foreach (var c in m.Curves) yield return TrailCurve(c);
                foreach (var (at, a) in m.Values) yield return $"value {at.Parameter}.{at.Component} {a.Source} {Value(a.Value)}";
            }
        }
    }

    static string TrailCurve(TrailFile.Curve c) => $"curve {c.Source} {c.Unknown} {c.Unknown2} {c.Values.Parameter} {c.Values.Component} {(c.Values.Interpolated ? 1 : 0)}{Keys(c.Values)}";
    static string Keys(ParticleFile.Curve c) => string.Concat(c.Keys.Select(k => $" {k.Time}:{Bits(k.Value)}"));
    static string Texture(ParticleFile.TextureUse t) => $"texture {t.Type} {Bits(t.ScrollU)} {Bits(t.ScrollV)} {Hex(t.Raw)}{string.Concat(t.Frames.Select(f => " |" + Join(f.Length < 7 ? [.. f, .. new float[7 - f.Length]] : f)))}";

    static IEnumerable<string> Nodes(ParticleFile.Node n)
    {
        yield return $"node {Text(n.Name)} {(int)n.Type} {n.SubType} {Hex(n.Head[32..138])} {Hex(n.Head[146..148])} {Hex(n.Data[..Math.Min(n.Data.Length, 112)])} children {n.Children.Count} textures {string.Join(",", n.Textures)}";
        if (n.Shape is { } s) yield return $"shape {Join(s.Points.SelectMany(p => p))} {(s.Mesh is null ? "none" : Hex(s.Mesh))}";
        foreach (var c in n.Curves) yield return Curve(c);
        foreach (var (at, v) in n.Values) yield return $"value {at:x} {Value(v)}";
        foreach (var m in n.Modifiers)
        {
            yield return $"modifier {m.Kind} {m.Unknown}";
            foreach (var c in m.Curves) yield return Curve(c);
            foreach (var (at, v) in m.Values) yield return $"value {at.Parameter}.{at.Component} {Value(v)}";
        }
        foreach (string line in n.Children.SelectMany(Nodes)) yield return line;
    }

    static string Join(IEnumerable<float> values) => string.Concat(values.Select(f => " " + Bits(f)));
    static string Curve(ParticleFile.Curve c) => $"curve {c.Parameter} {c.Component} {(c.Interpolated ? 1 : 0)} {c.Loop} {c.Unknown} {Bits(c.Default)} {c.Length}{Keys(c)}";
    static string Value(AnimatedValue v) => $"{(v.Animated ? 1 : 0)}{(v.Loops ? 1 : 0)}{(v.Interpolated ? 1 : 0)}{Join(v.Fixed)}{string.Concat(v.Frames.Select(f => $" | {Bits(f.Time)}{Join(f.Values)}"))}";
    static string Hex(byte[] data) => Convert.ToHexStringLower(data);
    static IEnumerable<string> Bones(Skeleton s)
    {
        foreach (var b in s.Bones) yield return $"bone {Text(b.Name)} {string.Join(",", b.Links)}{string.Concat(b.Matrix.Concat(b.InverseBind ?? []).Select(f => " " + Bits(f)))}";
        foreach (var c in s.Chains) yield return $"chain {c.Kind}{string.Concat(c.Bones.Select(b => $" {Text(b.Bone)}={Bits(b.Weight)}"))}";
    }

    static IEnumerable<string> Models(Model model)
    {
        yield return $"version {model.Version}";
        foreach (string line in Bones(model.Skeleton)) yield return line;
        foreach (var p in model.Parts)
        {
            yield return $"part {Text(p.Name)} {Text(p.Bone?.Name)}";
            foreach (var set in p.MeshSets) foreach (var m in set)
            {
                yield return $"mesh {m.Flags:x}";
                foreach (var v in m.Vertices)
                    yield return $"vertex {v.Color:x8} {v.Bones:x8}{string.Concat(new[] { v.Position.X, v.Position.Y, v.Position.Z, v.Normal.X, v.Normal.Y, v.Normal.Z, v.Tangent.X, v.Tangent.Y, v.Tangent.Z, v.Uv.X, v.Uv.Y, v.Uv2.X, v.Uv2.Y, v.Weights.X, v.Weights.Y, v.Weights.Z, v.Weights.W }.Select(f => " " + Bits(f)))}";
                foreach (var g in m.Groups)
                {
                    yield return $"group {Text(g.Material)} {g.TextureList}{string.Concat(g.Textures.Select(t => $" {t.Raw[0]},{t.Raw[1]},{t.Raw[2] & 15},{t.Raw[2] >> 4},{t.Raw[3] & 15},{t.Raw[3] >> 4},{BitConverter.ToUInt32(t.Raw, 4):x8},{BitConverter.ToUInt32(t.Raw, 8):x8}"))}";
                    foreach (var s in g.Pieces) yield return $"piece {Text(s.Material)} {s.TextureList}{string.Concat(s.Center.Select(f => " " + Bits(f)))} {string.Join(",", s.Indices)} {string.Join(",", s.Bones)}";
                }
            }
        }
    }

    static string Bits(float f) => BitConverter.SingleToInt32Bits(f).ToString("x8");
    static string Text(string? s) => s is null ? "null" : "'" + string.Concat(s.Select(c => c is >= ' ' and <= '~' ? c.ToString() : $"\\u{(int)c:x4}")) + "'";
    public static string Fnv(byte[] data) { uint h = 2166136261; foreach (byte b in data) h = (h ^ b) * 16777619; return h.ToString("x8"); }
}
