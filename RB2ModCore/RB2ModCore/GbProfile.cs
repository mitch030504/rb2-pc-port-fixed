using System.Collections.Generic;

namespace RB2ModCore;

public sealed record GbProfile(GbMod Mod, string Text, int Downloads, List<GbFile> Files);
