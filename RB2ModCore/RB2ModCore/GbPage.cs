using System.Collections.Generic;

namespace RB2ModCore;

public sealed record GbPage(List<GbMod> Mods, int Total, bool Complete);
