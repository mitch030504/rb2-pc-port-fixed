using System.Collections.Generic;

namespace RB2Launcher;

public sealed record ContentInfo(string Version, IReadOnlyList<ContentPart> Parts);
