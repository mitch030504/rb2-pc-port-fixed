namespace RB2Launcher;

public sealed record ContentPart(string Name, string Title, string Zip, string ZipSha256, long ZipSize, string Url, string ListSha256, string ListUrl, long Bytes, int Count);
