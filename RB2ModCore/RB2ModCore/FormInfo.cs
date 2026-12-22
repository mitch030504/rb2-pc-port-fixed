using System.Collections.Generic;

namespace RB2ModCore;

public sealed record FormInfo(int Id, string Name, int PresentationId, IReadOnlyList<int> Destinations);
