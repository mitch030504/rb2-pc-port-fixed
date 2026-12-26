using System;
using System.Collections.Generic;
using RB2ModCore;

namespace RB2Launcher;

/// <summary>The launcher's settings under the names that the new game program has for them.</summary>
public static class NativeSettings
{
	private static readonly Dictionary<string, string> Controls = new()
	{
		["left_up"] = "lstick_up", ["left_down"] = "lstick_down", ["left_left"] = "lstick_left", ["left_right"] = "lstick_right",
		["right_up"] = "rstick_up", ["right_down"] = "rstick_down", ["right_left"] = "rstick_left", ["right_right"] = "rstick_right",
		["left_thumb"] = "lstick_press", ["right_thumb"] = "rstick_press"
	};

	private static readonly Dictionary<string, string> Keys = new()
	{
		["Control"] = "Ctrl", ["Enter"] = "Return", ["Equals"] = "Plus", ["Backquote"] = "Backtick", ["LeftBracket"] = "LBracket", ["RightBracket"] = "RBracket",
		["NumpadMultiply"] = "NumpadStar", ["NumpadAdd"] = "NumpadPlus", ["NumpadSubtract"] = "NumpadMinus",
		["NumpadDivide"] = "NumpadSlash"
	};

	/// <summary>The program has no name for these keys.</summary>
	public static bool Knows(string key) => key is not ("IntlBackslash" or "NumpadDecimal" or "VK_C1" or "VK_C2");

	/// <summary>One line of the EXTRAS page: a setting of the game itself, with its values and their names. The first is the default. Without any it is a text.</summary>
	public sealed record Extra(string Setting, string Title, string Hint, (object Value, string Name)[] Choices);

	public static readonly Extra[] Extras =
	[
		new("kernel.user_language", "Language", "Of the game's own menus and texts. Can only be set here.", [(1, "English"), (4, "Français"), (5, "Español"), (3, "Deutsch"), (6, "Italiano"), (2, "日本語 (Japanese)")]),
		new("gpu.anisotropic_override", "Texture filtering", "Keeps floors and walls sharp when seen at an angle.", [(-1, "Game default"), (2, "2×"), (3, "4×"), (4, "8×"), (5, "16×")]),
		new("rb2.frame_rate", "Frame rate", "120 needs a 120 Hz screen and a strong graphics card.", [(60, "60"), (120, "120")]),
		new("rb2.fsr", "Sharp enlarging (FSR)", "For a window larger than the internal resolution.", [(true, "On"), (false, "Off")]),
		new("rb2.sharper_image", "Sharper image", "Removes the slight blur, and the outline around fighters.", [(false, "Off"), (true, "On")]),
		new("rb2.soft_bloom", "Bloom", "How strongly bright light glows.", [(false, "Original"), (true, "Soft")]),
		new("rb2.rising_rocks", "Rising Rocks", "Stones and dust rise round a fighter who charges ki.", [(false, "Off"), (true, "On")]),
		new("rb2.raging_rain", "Raging Rain", "It rains while a fighter is in Raging Soul.", [(false, "Off"), (true, "On")]),
		new("rb2.planet_destruction", "Planet Destruction", "An ultimate attack on an opponent with less than 45% health is seen from space.", [(false, "Off"), (true, "On")]),
		new("rb2.tag_team", "Tag Team", "In Team Battle and Power Battle the whole team fights at once.", [(1, "Off"), (2, "2 against 2"), (3, "3 against 3"), (4, "Battle Royale")]),
		new("rb2.control_style", "Buttons in a fight", "Menus keep the game's own buttons.", [("rb2", "Raging Blast 2"), ("bt3", "Budokai Tenkaichi 3")]),
		new("rb2.instant_triggers", "Instant triggers", "A trigger counts as fully pressed as soon as it moves. Not for worn triggers.", [(false, "Off"), (true, "On")]),
		new("rb2.super_rise_assist", "Super Rise Assist", "Ascend and Descend together start a Super Rise. Always off online.", [(false, "Off"), (true, "On")]),
		new("rb2.online", "Online play", "The game's menu Xbox LIVE works between two PCs.", [(false, "Off"), (true, "On")]),
		new("rb2.online_name", "Name online", "Up to 15 letters, without accents.", []),
		new("rb2.online_address", "Friend's address", "Where to look for a match outside your own network. Whoever creates one leaves it empty.", [])
	];

	/// <summary>Which of its choices is set now.</summary>
	public static int Chosen(string root, Extra extra)
	{
		string? now = NativeGame.Load(root, extra.Setting);
		return Math.Max(0, Array.FindIndex(extra.Choices, choice => string.Equals(FormattableString.Invariant($"{choice.Value}"), now, StringComparison.OrdinalIgnoreCase)));
	}

	/// <summary>Takes over what the player changed in the game's own settings menu.</summary>
	public static void Load(string root, LauncherSettings settings, InputSettings input)
	{
		if (int.TryParse(NativeGame.Load(root, "gpu.resolution_scale_y"), out int scale) && scale is >= 1 and <= 4)
			(settings.InternalWidth, settings.InternalHeight) = NativeGame.Load(root, "rb2.three_quarters") == "true" ? ((uint)scale * 960, (uint)scale * 540) : ((uint)scale * 1280, (uint)scale * 720);
		if (bool.TryParse(NativeGame.Load(root, "gpu.vsync"), out bool vsync))
			settings.VSync = vsync;
		if (NativeGame.Load(root, "rb2.button_icons") is string icons)
			input.Icons = icons == "playstation" ? ButtonIconStyle.PlayStation : ButtonIconStyle.Xbox;
	}

	public static void Save(string root, LauncherSettings settings, InputSettings input)
	{
		int scale = (int)Math.Clamp((settings.InternalHeight + 719) / 720, 1, 8);  // times 720p, or three quarters of that: 540p and 1080p
		bool window = settings.DisplayMode == LauncherDisplayMode.Windowed;
		Dictionary<string, object> values = new()
		{
			["ui.monitor"] = settings.DisplayIndex,
			["ui.fullscreen"] = !window,
			["ui.fullscreen_exclusive"] = settings.DisplayMode == LauncherDisplayMode.Fullscreen,
			["ui.window_width"] = window ? (int)settings.WindowWidth : 0,
			["ui.window_height"] = window ? (int)settings.WindowHeight : 0,
			["gpu.resolution_scale_x"] = scale,
			["gpu.resolution_scale_y"] = scale,
			["rb2.three_quarters"] = settings.InternalHeight is 540 or 1080,
			["gpu.vsync"] = settings.VSync,
			["gpu.xenos.swap_post_effect"] = settings.Msaa switch { 1 => "none", 2 => "fxaa", _ => "fxaa_extreme" },
			["log.file"] = settings.DiagnosticLog,
			["rb2.button_icons"] = input.Icons == ButtonIconStyle.PlayStation ? "playstation" : "xbox",
			["hid.mnk_mode"] = true
		};
		foreach ((string control, string key) in input.Keys)
			values["hid.keybind_" + Controls.GetValueOrDefault(control, control)] = Keys.GetValueOrDefault(key, key);
		NativeGame.Save(root, values);
	}
}
