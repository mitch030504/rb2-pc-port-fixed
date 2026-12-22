namespace RB2Launcher;

public sealed class LauncherSettings
{
	public int DisplayIndex { get; set; }

	public LauncherDisplayMode DisplayMode { get; set; } = LauncherDisplayMode.Borderless;

	public uint WindowWidth { get; set; } = 1920u;

	public uint WindowHeight { get; set; } = 1080u;

	public uint InternalWidth { get; set; } = 1920u;

	public uint InternalHeight { get; set; } = 1080u;

	public bool VSync { get; set; } = true;

	public uint Msaa { get; set; } = 1u;

	public bool DiagnosticLog { get; set; } = true;
}
