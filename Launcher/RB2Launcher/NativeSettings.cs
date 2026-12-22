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

	public static void Save(string root, LauncherSettings settings, InputSettings input)
	{
		int scale = (int)Math.Clamp((settings.InternalHeight + 719) / 720, 1, 8);  // the program knows whole steps of 720p only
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
			["gpu.vsync"] = settings.VSync,
			["gpu.xenos.swap_post_effect"] = settings.Msaa switch { 1 => "none", 2 => "fxaa", _ => "fxaa_extreme" },
			["log.file"] = settings.DiagnosticLog,
			["hid.mnk_mode"] = true
		};
		foreach ((string control, string key) in input.Keys)
			values["hid.keybind_" + Controls.GetValueOrDefault(control, control)] = Keys.GetValueOrDefault(key, key);
		NativeGame.Save(root, values);
	}
}
