using System;
using System.IO;
using System.Linq;
using System.Security.Cryptography;
using System.Text;
using Avalonia.Input;

namespace RB2Launcher;

public static class SelfTest
{
	public static int Run()
	{
		string text = Path.Combine(Path.GetTempPath(), "rb2-launcher-self-test-" + Guid.NewGuid().ToString("N"));
		try
		{
			GraphicsSettingsService graphicsSettingsService = new GraphicsSettingsService(text);
			LauncherSettings launcherSettings = graphicsSettingsService.Load();
			Check(launcherSettings.InternalWidth == 1920 && launcherSettings.InternalHeight == 1080, "recommended defaults");
			LauncherSettings launcherSettings2 = new LauncherSettings
			{
				DisplayIndex = 1,
				DisplayMode = LauncherDisplayMode.Windowed,
				WindowWidth = 1600u,
				WindowHeight = 900u,
				InternalWidth = 1280u,
				InternalHeight = 720u,
				VSync = false,
				Msaa = 8u,
				DiagnosticLog = true
			};
			graphicsSettingsService.Save(launcherSettings2);
			LauncherSettings launcherSettings3 = graphicsSettingsService.Load();
			Check(launcherSettings3.DisplayIndex == launcherSettings2.DisplayIndex, "display persistence");
			Check(launcherSettings3.DisplayMode == launcherSettings2.DisplayMode, "display mode persistence");
			Check(launcherSettings3.WindowWidth == 1600 && launcherSettings3.WindowHeight == 900, "window persistence");
			Check(launcherSettings3.InternalWidth == 1280 && launcherSettings3.InternalHeight == 720, "internal resolution persistence");
			Check(!launcherSettings3.VSync, "VSync persistence");
			Check(launcherSettings3.Msaa == 8, "MSAA persistence");
			Check(launcherSettings3.DiagnosticLog, "diagnostic log persistence");
			Check(File.ReadAllText(graphicsSettingsService.DiagnosticsPath).Contains("[diagnostics]") && File.ReadAllText(graphicsSettingsService.DiagnosticsPath).Contains("logging=true"), "game-readable diagnostics file");
			graphicsSettingsService.Save(new LauncherSettings());
			Check(File.Exists(graphicsSettingsService.LastGoodPath), "last-good snapshot");
			byte[] packed = [.. "STPZ"u8, .. new byte[12], .. "SCD0"u8, 0, 0, 0, 7, .. new byte[8], .. "SCL0"u8, 0, 0, 0, 7, 0, 0, 0, 21, .. new byte[4], 4, (byte)'a', (byte)'b', 11, 2];
			Check(Encoding.ASCII.GetString(DiscArt.Unpack(packed)) == "abababa", "a packed file of the disc");
			Check(Enumerable.Range(0, 128 * 64).Select(i => DiscArt.Place(i % 128, i / 128, 128)).Order().SequenceEqual(Enumerable.Range(0, 128 * 64).Select(i => i * 16)), "every part of a picture has its own place");
			Check(UpdateService.AddMissingKey("a=1\n", "", "b", "2") == "a=1\nb=2\n", "missing setting added");
			Check(UpdateService.AddMissingKey("a=1\n", "", "a", "9") == "a=1\n", "existing setting kept");
			Check(UpdateService.AddMissingKey("[x]\na=1\n[y]\nb=2\n", "x", "c", "3") == "[x]\na=1\nc=3\n[y]\nb=2\n", "setting added to its section");
			Check(UpdateService.AddMissingKey("[x]\na=1\n", "y", "a", "2") == "[x]\na=1\n\n[y]\na=2\n", "section added");
			Check(UpdateService.AddMissingKey("; a=5\n", "", "a", "1") == "; a=5\na=1\n", "a comment is not a setting");
			File.WriteAllText(Path.Combine(text, "rb2.toml"), "[gpu]\nother = 1\nvsync = true\n\n[ui.bind]\nconsole = \"F9\"\n");
			string iso = Path.Combine(text, OperatingSystem.IsWindows() ? "game.iso" : "ga\"me.iso");  // Windows allows no quotes, but its paths have backslashes
			File.WriteAllText(iso, "");
			NativeSettings.Save(text, launcherSettings2, new InputSettings(text));
			RB2ModCore.NativeGame.Save(text, [new("title.game_root", iso)]);
			string toml = File.ReadAllText(Path.Combine(text, "rb2.toml"));
			Check(toml.Contains("[gpu]\n") && toml.Contains("\nvsync = false\n") && !toml.Contains("vsync = true") && toml.Contains("other = 1") && toml.Contains("console = \"F9\""), "the new program's settings: changed and others kept");
			Check(toml.Split("[hid]").Length == 2 && toml.Contains("keybind_start = \"Return\"") && toml.Contains("window_width = 1600"), "the new program's settings: keys and window");
			Check(RB2ModCore.NativeGame.Source(text) == iso, "the new program's settings: the game's place");
			RB2ModCore.NativeGame.Save(text, [new("gpu.resolution_scale_y", 3), new("gpu.vsync", true), new("rb2.instant_triggers", true), new("gpu.anisotropic_override", 4), new("rb2.frame_rate", 120), new("rb2.online_name", "Ann \"A\"")]);  // as the game's own menu does
			LauncherSettings fromGame = new LauncherSettings();
			NativeSettings.Load(text, fromGame, new InputSettings(text));
			Check(fromGame.InternalWidth == 3840 && fromGame.InternalHeight == 2160 && fromGame.VSync, "the new program's settings: changes from its own menu are kept");
			foreach (uint height in new uint[] { 540, 720, 1080, 1440, 2160, 2880 })
			{
				NativeSettings.Save(text, new LauncherSettings { InternalWidth = height / 9 * 16, InternalHeight = height }, new InputSettings(text));
				LauncherSettings again = new LauncherSettings();
				NativeSettings.Load(text, again, new InputSettings(text));
				Check(again.InternalHeight == height && again.InternalWidth == height / 9 * 16, "the new program's settings: picture size");
			}
			Check(NativeSettings.Extras.Select(extra => NativeSettings.Chosen(text, extra)).SequenceEqual([0, 3, 1, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0]) && RB2ModCore.NativeGame.Load(text, "rb2.online_name") == "Ann \"A\"", "the new program's settings: extras");
			string save = Path.Combine(text, "user", "1", "2", "DB_SAVE");
			Directory.CreateDirectory(Path.GetDirectoryName(save)!);
			File.WriteAllText(save, "mine");
			string backup = RB2ModCore.NativeGame.UnlockAll(text, true)!;
			Check(File.ReadAllText(Path.Combine(backup, "1", "2", "DB_SAVE")) == "mine" && File.ReadAllText(save) == "mine" && File.ReadAllText(Path.Combine(text, "rb2.toml")).Contains("unlock_all = true"), "unlock all: the save is copied and the game told");
			Check(RB2ModCore.NativeGame.Saves(text).Length == 1, "unlock all: a copy does not count as a save");
			string log = Path.Combine(Directory.CreateDirectory(Path.Combine(text, "logs")).FullName, "rb2.log");
			File.WriteAllText(log, "from '/Users/Zoë/rb2/a.so' and '/Users/Zoë\\b', not '/Users/Zoë2/c' ü");
			RB2ModCore.NativeGame.HideHome(text, "/Users/Zoë");
			Check(File.ReadAllText(log) == "from '~/rb2/a.so' and '~\\b', not '/Users/Zoë2/c' ü", "logs without the home folder");
			string fullName = Directory.CreateDirectory(Path.Combine(text, "downloads")).FullName;
			byte[] array = new byte[4] { 1, 2, 3, 4 };
			string zipSha = Convert.ToHexString(SHA256.HashData(array));
			GameUpdate game = new GameUpdate("1", "", "RB2_Update_1.zip", zipSha, "", Array.Empty<string>(), Array.Empty<ConfigLine>());
			File.WriteAllBytes(Path.Combine(fullName, "RB2_Update_1.zip"), (ReadOnlySpan<byte>)new byte[2] { 1, 2 });
			Check(UpdateService.FindPackageAsync(fullName, game).GetAwaiter().GetResult() == null, "unfinished download refused");
			File.WriteAllBytes(Path.Combine(fullName, "RB2_Update_1 (1).zip"), array);
			Check(UpdateService.FindPackageAsync(fullName, game).GetAwaiter().GetResult()?.EndsWith("(1).zip") ?? false, "finished download found");
			Check(graphicsSettingsService.Load().DiagnosticLog, "diagnostic log defaults to on");
			byte[] json = List($"{{\"version\":\"1.1\",\"exe_sha256\":\"E\",\"full_url\":\"https://full\",\"zip\":\"a.zip\",\"zip_sha256\":\"A\",\"url\":\"https://x/a.zip\",\"packages\":[{Package("A", "0.9")},{Package("B", "1.0")}]}}");
			GameUpdate game2 = UpdateService.Parse(json, "0.9").Game;
			Check((object)game2 != null && !game2.NeedsFullDownload && game2.ZipSha256 == "A" && game2.Base == "0.9" && game2.Delete.SequenceEqual(new _003C_003Ez__ReadOnlySingleElementList<string>("old_A.txt")), "the old base gets its own package");
			GameUpdate game3 = UpdateService.Parse(json, "1.0").Game;
			Check((object)game3 != null && !game3.NeedsFullDownload && game3.ZipSha256 == "B" && game3.DownloadUrl == "https://x/B.zip" && game3.KnownZips.SequenceEqual(new _003C_003Ez__ReadOnlyArray<string>(new string[2] { "A", "B" })), "the new base gets the small one");
			GameUpdate game4 = UpdateService.Parse(json, "0.8").Game;
			Check((object)game4 != null && game4.NeedsFullDownload && game4.DownloadUrl == "https://full", "a base with no package needs the full game");
			UpdateService.NativeRelease? Release(string tag) => UpdateService.ParseNativeRelease(Encoding.UTF8.GetBytes($"{{\"tag_name\":\"{tag}\",\"html_url\":\"https://elsewhere\"}}"), new Version(1, 1, 0, 0));
			Check(Release("v1.1.1")?.Page == "https://github.com/" + UpdateService.NativeRepository + "/releases/tag/v1.1.1" && Release("v1.2") != null, "a newer release is offered");
			Check(Release("v1.1.0") == null && Release("v1.1") == null && Release("v1.0.18") == null && Release("nightly") == null, "the same, an older or a nameless release is not offered");
			byte[] json2 = List("{\"version\":\"0.9.6\",\"exe_sha256\":\"E\",\"zip\":\"L.zip\",\"zip_sha256\":\"L\",\"url\":\"https://x/L.zip\",\"delete\":[],\"config\":[]}");
			game4 = UpdateService.Parse(json2, "0.9").Game;
			Check((object)game4 != null && !game4.NeedsFullDownload && game4.ZipSha256 == "L", "a list from before the bases serves the first base");
			game4 = UpdateService.Parse(json2, "1.0").Game;
			int condition;
			if ((object)game4 != null && game4.NeedsFullDownload)
			{
				string downloadUrl = game4.DownloadUrl;
				condition = ((downloadUrl == UpdateService.FullGamePage) ? 1 : 0);
			}
			else
			{
				condition = 0;
			}
			Check((byte)condition != 0, "and no other");
			Check(UpdateService.ReadInstalledRelease(text) == new InstalledRelease("0.9", null), "a game without release.json is the first base");
			Directory.CreateDirectory(Path.Combine(text, "assets"));
			File.WriteAllText(Path.Combine(text, "assets", "release.json"), "{\"base\":\"1.0\",\"version\":\"1.1\"}");
			Check(UpdateService.ReadInstalledRelease(text) == new InstalledRelease("1.0", "1.1"), "release.json read");
			Check(LauncherEnvironment.IsInstallWritable(text), "writable install probe");
			InputSettings inputSettings = InputSettings.Load(text);
			Check(inputSettings.Keys["a"] == "Space" && inputSettings.Controller[0] == PadButton.A, "input defaults");
			inputSettings.SetKey("a", "J");
			Check(inputSettings.Keys["a"] == "J" && inputSettings.Keys["x"] == "Space", "a key in use swaps");
			inputSettings.SetPad(PadButton.A, PadButton.B);
			Check(inputSettings.Controller[0] == PadButton.B && inputSettings.Controller[1] == PadButton.A, "a button in use swaps");
			inputSettings.SetKey("dpad_up", "F5");
			inputSettings.SetKey("dpad_down", "VK_C1");
			inputSettings.Icons = ButtonIconStyle.PlayStation;
			inputSettings.Save();
			byte[] array2 = File.ReadAllBytes(inputSettings.Path);
			Check(array2.Length > 3 && array2[0] == 35, "Input.ini has no BOM");
			string text2 = File.ReadAllText(inputSettings.Path);
			Check(text2.Contains("[keyboard]\n") && text2.Contains("a=J\n") && text2.Contains("x=Space\n") && text2.Contains("dpad_up=F5\n"), "keyboard section");
			Check(text2.Contains("[controller]\n") && text2.Contains("a=B\n") && text2.Contains("b=A\n"), "controller section");
			InputSettings inputSettings2 = InputSettings.Load(text);
			Check(inputSettings2.Keys["dpad_down"] == "VK_C1" && inputSettings2.Icons == ButtonIconStyle.PlayStation && inputSettings2.Controller[0] == PadButton.B, "Input.ini round trip");
			Check(KeyNames.FromKey(Key.F10) == null && KeyNames.FromKey(Key.LeftAlt) == null, "Alt and F10 cannot be bound");
			Check(KeyNames.FromKey(Key.OemSemicolon) == "Semicolon" && KeyNames.FromKey(Key.NumPad7) == "Numpad7" && KeyNames.FromKey(Key.RightShift) == "Shift", "key names match the game's");
			Check(KeyNames.Normalize("vk_12") == null && KeyNames.Normalize("f10") == null && KeyNames.Normalize("ctrl") == "Control", "the game's refusals are refused here too");
			byte[] array3 = new byte[64];
			array3[0] = 1;
			array3[1] = 128;
			array3[2] = 0;
			array3[3] = 128;
			array3[4] = byte.MaxValue;
			array3[5] = byte.MaxValue;
			array3[8] = 32;
			array3[9] = 32;
			Check(PlayStationPads.TryParse(3302, 64, array3, out var state) && state.Buttons == 4113 && state.LeftTrigger == byte.MaxValue && state.RightTrigger == 0 && state.ThumbLY > 30000 && state.ThumbLX == 0 && state.ThumbRY < -30000, "DualSense USB report");
			byte[] array4 = new byte[78];
			array4[0] = 1;
			byte b;
			array4[4] = (b = 128);
			array4[1] = (array4[2] = (array4[3] = b));
			array4[5] = 72;
			array4[6] = 5;
			Check(PlayStationPads.TryParse(3302, 78, array4, out var state2) && state2.Buttons == 8448 && state2.LeftTrigger == byte.MaxValue, "DualSense Bluetooth simple report");
			byte[] array5 = new byte[78];
			array5[0] = 49;
			array5[5] = (b = 128);
			array5[2] = (array5[3] = (array5[4] = b));
			array5[9] = 20;
			array5[10] = 144;
			Check(PlayStationPads.TryParse(3302, 78, array5, out var state3) && state3.Buttons == 16546, "DualSense Bluetooth full report");
			byte[] array6 = new byte[547];
			array6[0] = 17;
			array6[6] = (b = 128);
			array6[3] = (array6[4] = (array6[5] = b));
			array6[7] = 134;
			array6[8] = 2;
			array6[11] = 200;
			Check(PlayStationPads.TryParse(2508, 547, array6, out var state4) && state4.Buttons == 33284 && state4.RightTrigger == 200, "DualShock 4 Bluetooth report");
			Check(!PlayStationPads.TryParse(3302, 64, new byte[3] { 5, 1, 2 }, out var _), "other reports ignored");
			using (PlayStationPads playStationPads = new PlayStationPads())
			{
				playStationPads.Read();
				Console.WriteLine($"PlayStation pads connected: {playStationPads.Connected}");
			}
			Console.WriteLine("PASS: launcher settings contract");
			return 0;
		}
		catch (Exception value)
		{
			Console.Error.WriteLine(value);
			return 1;
		}
		finally
		{
			try
			{
				if (Directory.Exists(text))
				{
					Directory.Delete(text, recursive: true);
				}
			}
			catch
			{
			}
		}
		static byte[] List(string text3)
		{
			return Encoding.UTF8.GetBytes("{\"launcher\":{\"version\":\"1.0.2\",\"asset\":\"RB2Launcher.exe\",\"sha256\":\"00\"},\"game\":" + text3 + "}");
		}
		static string Package(string zip, string? baseName = null)
		{
			return $"{{{((baseName == null) ? "" : ("\"base\":\"" + baseName + "\","))}\"zip\":\"{zip}.zip\",\"zip_sha256\":\"{zip}\",\"url\":\"https://x/{zip}.zip\",\"delete\":[\"old_{zip}.txt\"],\"config\":[]}}";
		}
	}

	private static void Check(bool condition, string contract)
	{
		if (!condition)
		{
			throw new InvalidOperationException("Launcher self-test failed: " + contract);
		}
	}
}
