using System.Collections.Generic;

namespace RB2ModCore;

public sealed record PackageInfo(string Kind, string Folder, int Id, string Name, bool RetailEdit, IReadOnlyList<FormInfo> Forms);
