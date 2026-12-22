namespace RB2Launcher;

public sealed record MsaaOption(uint Samples, string DisplayName)
{
	public override string ToString()
	{
		return DisplayName;
	}
}
