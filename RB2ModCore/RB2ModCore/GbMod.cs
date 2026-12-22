using System;
using System.Collections.Generic;

namespace RB2ModCore;

public sealed record GbMod(int Id, string Name, string Url, string Submitter, string Category, string Version, DateTimeOffset Added, DateTimeOffset Modified, int Likes, int Views, IReadOnlyList<GbImage> Images, bool Obsolete);
