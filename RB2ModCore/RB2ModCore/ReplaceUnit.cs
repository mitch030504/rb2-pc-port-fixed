using System.Collections.Generic;

namespace RB2ModCore;

public sealed record ReplaceUnit(string Name, List<(string Source, string Target)> Files, List<string> Keys)
{
	public string Summary => ReplaceMods.Describe(Keys);
}
