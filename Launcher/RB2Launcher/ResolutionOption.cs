namespace RB2Launcher;

public sealed record ResolutionOption(uint Width, uint Height, string DisplayName)
{
	public override string ToString()
	{
		return DisplayName;
	}
}
