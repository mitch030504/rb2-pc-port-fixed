using System.Buffers.Binary;
using static Skeleton;

/// <summary>Reader for .bsa skill timelines. Most fields are kept as raw bytes because their meaning is not confirmed.</summary>
public sealed class SkillTimeline
{
    /// <summary>End is the frame after the last one. For movement the DLL only uses Start.</summary>
    public sealed record Item(int Start, int End, byte[] Raw)
    {
        public int U16(int at) => BinaryPrimitives.ReadUInt16LittleEndian(Raw.AsSpan(at));
        public int I32(int at) => BinaryPrimitives.ReadInt32LittleEndian(Raw.AsSpan(at));
        public float F32(int at) => BinaryPrimitives.ReadSingleLittleEndian(Raw.AsSpan(at));
    }
    /// <summary>An effect played on impact: which .eepk to use, the skill it belongs to and the effect id.</summary>
    public sealed record ImpactEffect(int EepkKind, int SkillId, int EffectId, byte[] Raw);
    public sealed record Entry(int Slot, byte[] Head, List<ImpactEffect> ImpactEffects, List<byte[]> Expiry, SortedDictionary<int, List<Item>> Items, SkillTimeline Timeline)
    {
        /// <summary>Frames until NextOnExpiry starts.</summary>
        public int Life => BinaryPrimitives.ReadUInt16LittleEndian(Head.AsSpan(22));
        /// <summary>Entry started when this one ends, or -1.</summary>
        public int NextOnExpiry => BinaryPrimitives.ReadInt16LittleEndian(Head.AsSpan(26));
        /// <summary>Entry started when this one hits something, or -1.</summary>
        public int NextOnImpact => BinaryPrimitives.ReadInt16LittleEndian(Head.AsSpan(30));
    }

    /// <summary>Item types that are played. Next starts another entry when the script calls a function.</summary>
    public const int Next = 0, Movement = 1, Hitbox = 3, Effect = 6;
    const int HeadSize = 52, ImpactSize = 24, ExpirySize = 8, ItemHeadSize = 16;

    /// <summary>Data size of each item type. The DLL skips types that are not listed.</summary>
    static readonly Dictionary<int, int> ItemSizes = new()
    {
        [0] = 16, [1] = 48, [2] = 8, [3] = 64, [4] = 56, [6] = 24, [7] = 8, [8] = 24, [10] = 8, [12] = 20, [13] = 32, [14] = 88
    };

    public List<Entry> Entries { get; } = [];
    public Entry? Find(int slot) => Entries.Find(e => e.Slot == slot);

    public static SkillTimeline Read(byte[] file)
    {
        if (file.Length < 24 || !file.AsSpan(0, 4).SequenceEqual("#BSA"u8)) throw new InvalidDataException("Not a .bsa file.");
        try { return Parse(file); }
        catch (ArgumentOutOfRangeException e) { throw new InvalidDataException("The .bsa points outside the file.", e); }
    }

    static SkillTimeline Parse(byte[] file)
    {
        var timeline = new SkillTimeline();
        for (int slot = 0; slot < (short)U16(file, 18); slot++)
            if (I32(file, I32(file, 20) + slot * 4) is not 0 and var at) timeline.Entries.Add(ReadEntry(file, at, slot, timeline));
        return timeline;
    }

    static Entry ReadEntry(byte[] file, int start, int slot, SkillTimeline timeline)
    {
        var entry = new Entry(slot, Bytes(start, HeadSize), [], [], [], timeline);
        for (int i = 0, at = start + U16(file, start + 8); i < U16(file, start + 4); i++, at += ImpactSize)
            entry.ImpactEffects.Add(new ImpactEffect(U16(file, at), U16(file, at + 2), U16(file, at + 4), Bytes(at, ImpactSize)));
        for (int i = 0, at = start + U16(file, start + 12); i < U16(file, start + 6); i++, at += ExpirySize)
            entry.Expiry.Add(Bytes(at, ExpirySize));
        for (int i = 0, at = start + U16(file, start + 36); i < U16(file, start + 34); i++, at += ItemHeadSize)
        {
            int type = U16(file, at), count = (short)U16(file, at + 6), times = at + I32(file, at + 8), data = at + I32(file, at + 12);
            if (!ItemSizes.TryGetValue(type, out int size)) continue;
            entry.Items.Remove(type); // a second block of the same type replaces the first
            if (count < 1) continue;
            entry.Items[type] = [.. Enumerable.Range(0, count).Select(k => new Item(U16(file, times + k * 4), U16(file, times + k * 4 + 2), Bytes(data + k * size, size)))];
        }
        return entry;

        byte[] Bytes(int at, int size) => file.AsSpan(at, size).ToArray();
    }
}
