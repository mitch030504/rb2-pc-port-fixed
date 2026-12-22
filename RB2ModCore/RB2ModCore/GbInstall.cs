using System;

namespace RB2ModCore;

public sealed record GbInstall(string File, string Name, int ModId, int FileId, string Md5, string Version, DateTimeOffset FileDate, DateTimeOffset Installed, string Kind = "rb2mod");
