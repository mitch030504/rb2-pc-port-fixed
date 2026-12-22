namespace RB2Launcher;

public sealed record DisplayOption(int Index, string DisplayName, uint Width, uint Height, uint WorkWidth, uint WorkHeight)
{
	public override string ToString()
	{
		return DisplayName;
	}
}
