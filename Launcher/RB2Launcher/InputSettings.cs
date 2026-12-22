using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Text;

namespace RB2Launcher;

public sealed class InputSettings
{
	public static readonly KeyboardControl[] KeyboardControls = new KeyboardControl[24]
	{
		new KeyboardControl("left_up", "Left stick up", null, "L", "up"),
		new KeyboardControl("left_down", "Left stick down", null, "L", "down"),
		new KeyboardControl("left_left", "Left stick left", null, "L", "left"),
		new KeyboardControl("left_right", "Left stick right", null, "L", "right"),
		new KeyboardControl("right_up", "Right stick up", null, "R", "up"),
		new KeyboardControl("right_down", "Right stick down", null, "R", "down"),
		new KeyboardControl("right_left", "Right stick left", null, "R", "left"),
		new KeyboardControl("right_right", "Right stick right", null, "R", "right"),
		new KeyboardControl("a", "Dashing", PadButton.A, null, null),
		new KeyboardControl("b", "Signature Skills", PadButton.B, null, null),
		new KeyboardControl("x", "Melee", PadButton.X, null, null),
		new KeyboardControl("y", "Ki Blast/Smash Attack", PadButton.Y, null, null),
		new KeyboardControl("left_shoulder", "Jump/Ascend", PadButton.LB, null, null),
		new KeyboardControl("right_shoulder", "Defense", PadButton.RB, null, null),
		new KeyboardControl("left_trigger", "Descend", PadButton.LT, null, null),
		new KeyboardControl("right_trigger", "Switching/Transform", PadButton.RT, null, null),
		new KeyboardControl("left_thumb", "Left stick click", PadButton.LS, null, null),
		new KeyboardControl("right_thumb", "Right stick click", PadButton.RS, null, null),
		new KeyboardControl("dpad_up", "D-pad up", PadButton.DpadUp, null, null),
		new KeyboardControl("dpad_down", "D-pad down", PadButton.DpadDown, null, null),
		new KeyboardControl("dpad_left", "D-pad left", PadButton.DpadLeft, null, null),
		new KeyboardControl("dpad_right", "D-pad right", PadButton.DpadRight, null, null),
		new KeyboardControl("start", "Start", PadButton.Start, null, null),
		new KeyboardControl("back", "Back", PadButton.Back, null, null)
	};

	public static readonly string[] ControllerIds = new string[16]
	{
		"a", "b", "x", "y", "left_shoulder", "right_shoulder", "left_trigger", "right_trigger", "left_thumb", "right_thumb",
		"start", "back", "dpad_up", "dpad_down", "dpad_left", "dpad_right"
	};

	public static readonly Dictionary<string, string> DefaultKeys = new Dictionary<string, string>
	{
		["left_up"] = "W",
		["left_down"] = "S",
		["left_left"] = "A",
		["left_right"] = "D",
		["right_up"] = "Up",
		["right_down"] = "Down",
		["right_left"] = "Left",
		["right_right"] = "Right",
		["dpad_up"] = "1",
		["dpad_down"] = "2",
		["dpad_left"] = "3",
		["dpad_right"] = "4",
		["a"] = "Space",
		["b"] = "L",
		["x"] = "J",
		["y"] = "K",
		["left_shoulder"] = "Q",
		["right_shoulder"] = "E",
		["left_trigger"] = "Shift",
		["right_trigger"] = "Control",
		["left_thumb"] = "C",
		["right_thumb"] = "V",
		["start"] = "Enter",
		["back"] = "Backspace"
	};

	public Dictionary<string, string> Keys { get; } = new Dictionary<string, string>(DefaultKeys);

	public PadButton[] Controller { get; } = Enum.GetValues<PadButton>();

	public ButtonIconStyle Icons { get; set; }

	public string Path { get; }

	public static string ActionHint(PadButton button)
	{
		return button switch
		{
			PadButton.A => "Dashing", 
			PadButton.B => "Signature Skills", 
			PadButton.X => "Melee", 
			PadButton.Y => "Ki Blast/Smash Attack", 
			PadButton.LB => "Jump/Ascend", 
			PadButton.RB => "Defense", 
			PadButton.LT => "Descend", 
			PadButton.RT => "Switching/Transform", 
			PadButton.LS => "Left stick click", 
			PadButton.RS => "Right stick click", 
			PadButton.Start => "Start", 
			PadButton.Back => "Back", 
			PadButton.DpadUp => "D-pad up", 
			PadButton.DpadDown => "D-pad down", 
			PadButton.DpadLeft => "D-pad left", 
			_ => "D-pad right", 
		};
	}

	public InputSettings(string? root = null)
	{
		Path = System.IO.Path.Combine(root ?? LauncherEnvironment.InstallRoot, "Config", "Input.ini");
	}

	public static InputSettings Load(string? root = null)
	{
		InputSettings inputSettings = new InputSettings(root);
		if (!File.Exists(inputSettings.Path))
		{
			return inputSettings;
		}
		string text = "";
		foreach (string item in File.ReadLines(inputSettings.Path))
		{
			string text2 = item.Trim().TrimStart('\ufeff');
			if (text2.Length == 0 || text2.StartsWith('#') || text2.StartsWith(';'))
			{
				continue;
			}
			if (text2.StartsWith('[') && text2.EndsWith(']'))
			{
				string text3 = text2;
				text = text3.Substring(1, text3.Length - 1 - 1).Trim().ToLowerInvariant();
				continue;
			}
			int num = text2.IndexOf('=');
			if (num <= 0)
			{
				continue;
			}
			string text4 = text2.Substring(0, num).Trim().ToLowerInvariant();
			string text5 = text2.Substring(num + 1).Trim();
			switch (text)
			{
			case "keyboard":
				if (inputSettings.Keys.ContainsKey(text4))
				{
					string text6 = KeyNames.Normalize(text5);
					if (text6 != null)
					{
						inputSettings.Keys[text4] = text6;
					}
				}
				break;
			case "controller":
			{
				int num2 = Array.IndexOf(ControllerIds, text4);
				if (num2 >= 0)
				{
					PadButton? padButton = PadNames.Parse(text5);
					if (padButton.HasValue)
					{
						PadButton valueOrDefault = padButton.GetValueOrDefault();
						inputSettings.Controller[num2] = valueOrDefault;
					}
				}
				break;
			}
			case "launcher":
				if (text4 == "icons")
				{
					inputSettings.Icons = (text5.Equals("playstation", StringComparison.OrdinalIgnoreCase) ? ButtonIconStyle.PlayStation : ButtonIconStyle.Xbox);
				}
				break;
			}
		}
		return inputSettings;
	}

	public void ResetKeyboard()
	{
		foreach (var (key, value) in DefaultKeys)
		{
			Keys[key] = value;
		}
	}

	public void ResetController()
	{
		PadButton[] values = Enum.GetValues<PadButton>();
		Array.Copy(values, Controller, values.Length);
	}

	public void SetKey(string id, string name)
	{
		string value = Keys[id];
		foreach (string item in Keys.Keys.ToList())
		{
			if (item != id && Keys[item].Equals(name, StringComparison.OrdinalIgnoreCase))
			{
				Keys[item] = value;
			}
		}
		Keys[id] = name;
	}

	public void SetPad(PadButton button, PadButton source)
	{
		PadButton padButton = Controller[(int)button];
		for (int i = 0; i < Controller.Length; i++)
		{
			if (i != (int)button && Controller[i] == source)
			{
				Controller[i] = padButton;
			}
		}
		Controller[(int)button] = source;
	}

	public void Save()
	{
		Directory.CreateDirectory(System.IO.Path.GetDirectoryName(Path));
		StringBuilder stringBuilder = new StringBuilder().Append("# Dragon Ball: Raging Blast 2 - PC keyboard bindings\n").Append("# Mouse input is intentionally ignored.\n").Append("[keyboard]\n");
		KeyboardControl[] keyboardControls = KeyboardControls;
		foreach (KeyboardControl keyboardControl in keyboardControls)
		{
			stringBuilder.Append(keyboardControl.Id).Append('=').Append(Keys[keyboardControl.Id])
				.Append('\n');
		}
		stringBuilder.Append("\n# Controller: the physical button that presses each of the game's buttons (sticks stay as they are).\n").Append("[controller]\n");
		for (int j = 0; j < ControllerIds.Length; j++)
		{
			stringBuilder.Append(ControllerIds[j]).Append('=').Append(PadNames.Name(Controller[j]))
				.Append('\n');
		}
		stringBuilder.Append("\n# The launcher's button icons (the game ignores this section).\n").Append("[launcher]\n").Append("icons=")
			.Append((Icons == ButtonIconStyle.PlayStation) ? "playstation" : "xbox")
			.Append('\n');
		string text = Path + ".tmp";
		File.WriteAllText(text, stringBuilder.ToString(), new UTF8Encoding(encoderShouldEmitUTF8Identifier: false));
		File.Move(text, Path, overwrite: true);
	}
}
