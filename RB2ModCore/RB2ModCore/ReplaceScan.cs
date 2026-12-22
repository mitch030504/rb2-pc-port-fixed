using System.Collections.Generic;

namespace RB2ModCore;

public sealed record ReplaceScan(List<ReplaceUnit> Units, List<string> Skipped);
