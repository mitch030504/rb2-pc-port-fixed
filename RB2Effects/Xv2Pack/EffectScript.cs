using System.Globalization;
using System.Numerics;
using System.Text.Json;

/// <summary>Reader for script.json, which says what an effect pack plays and when.</summary>
public sealed class EffectScript
{
    /// <summary>One thing to play. Lengths of time are in frames. Null and default values mean the key was not given.</summary>
    public sealed record Item(string? Kind, int Bit, int Delay)
    {
        public int Frame { get; init; } = -1;
        public int Index { get; init; }
        public string? Eepk { get; init; }
        /// <summary>Slot number in the .eepk, not the id stored with the effect.</summary>
        public int Effect { get; init; }
        public string? Bone { get; init; }
        public string? FromBone { get; init; }
        /// <summary>One projectile entry of a .bac file, stored in the script as base64.</summary>
        public byte[]? Bac { get; init; }
        public string? Note { get; init; }
        public bool Off { get; init; }
        public int Start { get; init; }
        public int Duration { get; init; }
        public int Flags { get; init; }
        public float Param { get; init; }
        public Vector3 Position { get; init; }
        public Vector3 Move { get; init; }
        public Vector3 Turn { get; init; }
        public float Size { get; init; } = 1;
        public float Speed { get; init; } = 1;
        public int Skip { get; init; }
        public int Stop { get; init; }
    }

    public string Skill { get; private init; } = "";
    public int Id2 { get; private init; }
    public int Entry { get; private init; }
    public bool FollowTarget { get; private init; }
    public float TimeScale { get; private init; }
    public string? SkillEepk { get; private init; }
    public string? CharaEepk { get; private init; }
    public string? SkillBsa { get; private init; }
    public string? CommonBsa { get; private init; }
    public List<(int Bit, int Frame)> Anchors { get; } = [];
    public List<string?> Eepks { get; } = [];
    public Dictionary<int, string?> CommonEepks { get; } = [];
    public List<(string? Bone, int Parent)> Skeleton { get; } = [];
    public List<Item> Items { get; } = [];
    public List<string> Notes { get; } = [];

    public static EffectScript Read(ReadOnlyMemory<byte> json)
    {
        try
        {
            using JsonDocument document = JsonDocument.Parse(json);
            return Read(document.RootElement);
        }
        catch (Exception e) when (e is JsonException or KeyNotFoundException or InvalidOperationException or FormatException or OverflowException or IndexOutOfRangeException or ArgumentNullException)
        {
            throw new InvalidDataException("Bad script.json: " + e.Message, e);
        }
    }

    static EffectScript Read(JsonElement root)
    {
        var script = new EffectScript
        {
            Skill = Optional(root, "skill")?.GetString() ?? "",
            Id2 = root.GetProperty("id2").GetInt32(),
            Entry = Int(root, "entry"),
            FollowTarget = Optional(root, "followTarget")?.GetBoolean() ?? true,
            TimeScale = Positive(root, "timeScale"),
            SkillEepk = TextOnly(root, "skillEepk"),
            CharaEepk = TextOnly(root, "charaEepk"),
            SkillBsa = TextOnly(root, "skillBsa"),
            CommonBsa = TextOnly(root, "commonBsa")
        };
        foreach (JsonElement a in root.GetProperty("anchors").EnumerateArray()) script.Anchors.Add((a.GetProperty("bit").GetInt32(), a.GetProperty("frame").GetInt32()));
        if (Optional(root, "eepks") is { } eepks) foreach (JsonElement e in eepks.EnumerateArray()) script.Eepks.Add(e.GetString());
        if (Optional(root, "notes") is { } notes) foreach (JsonElement n in notes.EnumerateArray()) if (n.GetString() is { } note) script.Notes.Add(note);
        if (Optional(root, "commonEepks") is { } common) foreach (JsonProperty p in common.EnumerateObject()) script.CommonEepks[int.Parse(p.Name, CultureInfo.InvariantCulture)] = p.Value.GetString();
        if (Optional(root, "skeleton") is { } skeleton) foreach (JsonElement b in skeleton.EnumerateArray()) script.Skeleton.Add((b[0].GetString(), b[1].GetInt32()));
        foreach (JsonElement i in root.GetProperty("items").EnumerateArray())
            script.Items.Add(new Item(i.GetProperty("kind").GetString(), i.GetProperty("bit").GetInt32(), i.GetProperty("delay").GetInt32())
            {
                Frame = Int(i, "frame", -1),
                Index = Int(i, "index"),
                Eepk = Optional(i, "eepk")?.GetString(),
                Effect = Int(i, "effect"),
                Bone = Optional(i, "bone")?.GetString(),
                FromBone = TextOnly(i, "fromBone"),
                Off = Optional(i, "off")?.GetBoolean() ?? false,
                Bac = Optional(i, "bac") is { } bac ? Convert.FromBase64String(bac.GetString()!) : null,
                Start = Int(i, "start"),
                Duration = Int(i, "duration"),
                Flags = Int(i, "flags"),
                Param = Optional(i, "param")?.GetSingle() ?? 0,
                Note = Optional(i, "note")?.GetString(),
                Position = Vector(i, "position"),
                Move = Vector(i, "move"),
                Turn = Vector(i, "turn"),
                Size = Positive(i, "size"),
                Speed = Positive(i, "speed"),
                Skip = Math.Max(0, Int(i, "skip")),
                Stop = Math.Max(0, Int(i, "stop"))
            });
        return script;
    }

    static JsonElement? Optional(JsonElement of, string name) => of.TryGetProperty(name, out JsonElement value) ? value : null;
    static int Int(JsonElement of, string name, int missing = 0) => Optional(of, name)?.GetInt32() ?? missing;
    static float Positive(JsonElement of, string name) => Optional(of, name)?.GetSingle() is > 0 and var value ? value : 1;
    static string? TextOnly(JsonElement of, string name) => Optional(of, name) is { ValueKind: JsonValueKind.String } value ? value.GetString() : null;
    static Vector3 Vector(JsonElement of, string name) => Optional(of, name) is { } v ? new Vector3(v[0].GetSingle(), v[1].GetSingle(), v[2].GetSingle()) : default;
}
