using Avalonia.Media;

namespace RB2Launcher;

public static class Icons
{
	public static Geometry Download { get; } = Parse("M12 3.5v12 M7 11l5 5 5-5 M4 20.5h16");

	public static Geometry Info { get; } = Parse("M12 2.75a9.25 9.25 0 1 1 0 18.5a9.25 9.25 0 0 1 0-18.5Z M12 10.5V17 M12 7v.5");

	public static Geometry Display { get; } = Parse("M3.5 4.5h17a1 1 0 0 1 1 1v10a1 1 0 0 1-1 1h-17a1 1 0 0 1-1-1v-10a1 1 0 0 1 1-1Z M9 20.5h6 M12 16.5v4");

	public static Geometry Mode { get; } = Parse("M5 6.5h14a1 1 0 0 1 1 1v8.5H4V7.5a1 1 0 0 1 1-1Z M2 18.5h20");

	public static Geometry Resize { get; } = Parse("M14 3.5h6.5V10 M20.5 3.5l-7 7 M10 20.5H3.5V14 M3.5 20.5l7-7");

	public static Geometry Grid { get; } = Parse("M4 4h16v16H4Z M4 9.33h16 M4 14.67h16 M9.33 4v16 M14.67 4v16");

	public static Geometry Sync { get; } = Parse("M19.5 9a8 8 0 0 0-14.3-2.4 M4.5 3.5v3.6h3.6 M4.5 15a8 8 0 0 0 14.3 2.4 M19.5 20.5v-3.6h-3.6");

	public static Geometry Antialias { get; } = Parse("M3.5 20.5 20.5 3.5 M3.5 14h4v-3.5h3.5V7h3.5V3.5 M10.5 20.5h3.5V17h3.5v-3.5h3");

	public static Geometry Log { get; } = Parse("M6 2.75h8.5l4.5 4.5V21.25H6Z M14.5 2.75v4.5H19 M9 12h7 M9 15.5h7 M9 19h4");

	public static Geometry Reset { get; } = Parse("M4.5 12a7.5 7.5 0 1 0 2.2-5.3 M4.5 3.5v3.7h3.7");

	public static Geometry Save { get; } = Parse("M4 3.5h12.5l3.5 3.5v13.5H4Z M7.5 3.5v5h8v-5 M7.5 20.5v-6.5h9v6.5");

	public static Geometry Puzzle { get; } = Parse("M4 8h4a2 2 0 1 1 4 0h4v4a2 2 0 1 1 0 4v4H4v-4a2 2 0 1 0 0-4Z");

	public static Geometry Play { get; } = Parse("M7 4.5v15l12-7.5Z");

	public static Geometry Unlock { get; } = Parse("M5.5 11h13v9.5h-13Z M8.5 11V7.5a3.5 3.5 0 0 1 6.9-.9 M12 14.5v2.5");

	public static Geometry Disc { get; } = Parse("M12 3a9 9 0 1 0 0.01 0Z M12 9.5a2.5 2.5 0 1 0 0.01 0Z M12 5.5a6.5 6.5 0 0 0 -6.5 6.5");

	public static Geometry Folder { get; } = Parse("M3.5 6.5v12.5h17V8.5h-8.5l-2-2.5H3.5Z M3.5 10.5h17");

	public static Geometry Gamepad { get; } = Parse("M7 7h10a5 5 0 0 1 4.9 6l-.8 3.6a2.5 2.5 0 0 1-4.3 1.1L14.5 15h-5l-2.3 2.7a2.5 2.5 0 0 1-4.3-1.1L2.1 13A5 5 0 0 1 7 7Z M7.5 9.5v4 M5.5 11.5h4 M16 10.5v.1 M18 12.5v.1");

	public static Geometry YouTube { get; } = Parse("F1 M23.5 6.2a3 3 0 0 0-2.1-2.1C19.5 3.6 12 3.6 12 3.6s-7.5 0-9.4.5A3 3 0 0 0 .5 6.2 31 31 0 0 0 0 12a31 31 0 0 0 .5 5.8 3 3 0 0 0 2.1 2.1c1.9.5 9.4.5 9.4.5s7.5 0 9.4-.5a3 3 0 0 0 2.1-2.1A31 31 0 0 0 24 12a31 31 0 0 0-.5-5.8ZM9.6 15.6V8.4L15.8 12Z");

	public static Geometry Patreon { get; } = Parse("M4 2h4v20H4Zm11.2 0a6.8 6.8 0 1 1 0 13.6 6.8 6.8 0 0 1 0-13.6Z");

	public static Geometry Discord { get; } = Parse("F1 M20.317 4.3698a19.7913 19.7913 0 0 0-4.8851-1.5152a0.0741 0.0741 0 0 0-0.0785 0.0371c-0.211 0.3753-0.4447 0.8648-0.6083 1.2495c-1.8447-0.2762-3.68-0.2762-5.4868 0c-0.1636-0.3933-0.4058-0.8742-0.6177-1.2495a0.077 0.077 0 0 0-0.0785-0.037a19.7363 19.7363 0 0 0-4.8852 1.515a0.0699 0.0699 0 0 0-0.0321 0.0277C0.5334 9.0458-0.319 13.5799 0.0992 18.0578a0.0824 0.0824 0 0 0 0.0312 0.0561c2.0528 1.5076 4.0413 2.4228 5.9929 3.0294a0.0777 0.0777 0 0 0 0.0842-0.0276c0.4616-0.6304 0.8731-1.2952 1.226-1.9942a0.076 0.076 0 0 0-0.0416-0.1057c-0.6528-0.2476-1.2743-0.5495-1.8722-0.8923a0.077 0.077 0 0 1-0.0076-0.1277c0.1258-0.0943 0.2517-0.1923 0.3718-0.2914a0.0743 0.0743 0 0 1 0.0776-0.0105c3.9278 1.7933 8.18 1.7933 12.0614 0a0.0739 0.0739 0 0 1 0.0785 0.0095c0.1202 0.099 0.246 0.1981 0.3728 0.2924a0.077 0.077 0 0 1-0.0066 0.1276a12.2986 12.2986 0 0 1-1.873 0.8914a0.0766 0.0766 0 0 0-0.0407 0.1067c0.3604 0.698 0.7719 1.3628 1.225 1.9932a0.076 0.076 0 0 0 0.0842 0.0286c1.961-0.6067 3.9495-1.5219 6.0023-3.0294a0.077 0.077 0 0 0 0.0313-0.0552c0.5004-5.177-0.8382-9.6739-3.5485-13.6604a0.061 0.061 0 0 0-0.0312-0.0286ZM8.02 15.3312c-1.1825 0-2.1569-1.0857-2.1569-2.419c0-1.3332 0.9555-2.4189 2.157-2.4189c1.2108 0 2.1757 1.0952 2.1568 2.419c0 1.3332-0.9555 2.4189-2.1569 2.4189ZM15.9948 15.3312c-1.1825 0-2.1569-1.0857-2.1569-2.419c0-1.3332 0.9554-2.4189 2.1569-2.4189c1.2108 0 2.1757 1.0952 2.1568 2.419c0 1.3332-0.946 2.4189-2.1568 2.4189Z");

	public static Geometry Keyboard { get; } = Parse("M3.5 6.5h17a1 1 0 0 1 1 1v9a1 1 0 0 1-1 1h-17a1 1 0 0 1-1-1v-9a1 1 0 0 1 1-1Z M6 10h.01 M9 10h.01 M12 10h.01 M15 10h.01 M18 10h.01 M8 14h8");

	private static Geometry Parse(string data)
	{
		return StreamGeometry.Parse(data);
	}
}
