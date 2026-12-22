using System.Collections.Generic;

namespace RB2ModCore;

public sealed record ReplaceMod(string Path, string Name, bool Enabled, List<string> Keys);
