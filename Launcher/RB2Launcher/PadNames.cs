using System;

namespace RB2Launcher;

public static class PadNames
{
	private static readonly string[] Names = new string[16]
	{
		"A", "B", "X", "Y", "LB", "RB", "LT", "RT", "LS", "RS",
		"Start", "Back", "DpadUp", "DpadDown", "DpadLeft", "DpadRight"
	};

	public static string Name(PadButton button)
	{
		return Names[(int)button];
	}

	public static PadButton? Parse(string value)
	{
		int num = Array.FindIndex(Names, (string n) => n.Equals(value.Trim(), StringComparison.OrdinalIgnoreCase));
		if (num < 0)
		{
			return null;
		}
		return (PadButton)num;
	}

	public static string Label(PadButton button, ButtonIconStyle style)
	{
		if (style == ButtonIconStyle.PlayStation)
		{
			return button switch
			{
				PadButton.A => "Cross", 
				PadButton.B => "Circle", 
				PadButton.X => "Square", 
				PadButton.Y => "Triangle", 
				PadButton.LB => "L1", 
				PadButton.RB => "R1", 
				PadButton.LT => "L2", 
				PadButton.RT => "R2", 
				PadButton.LS => "L3", 
				PadButton.RS => "R3", 
				PadButton.Start => "Options", 
				PadButton.Back => "Share", 
				_ => DpadLabel(button), 
			};
		}
		string result;
		switch (button)
		{
		case PadButton.LS:
			result = "Left stick";
			break;
		case PadButton.RS:
			result = "Right stick";
			break;
		case PadButton.Start:
			result = "Menu";
			break;
		case PadButton.Back:
			result = "View";
			break;
		case PadButton.DpadUp:
		case PadButton.DpadDown:
		case PadButton.DpadLeft:
		case PadButton.DpadRight:
			result = DpadLabel(button);
			break;
		default:
			result = Name(button);
			break;
		}
		return result;
	}

	private static string DpadLabel(PadButton button)
	{
		return button switch
		{
			PadButton.DpadUp => "D-pad up", 
			PadButton.DpadDown => "D-pad down", 
			PadButton.DpadLeft => "D-pad left", 
			_ => "D-pad right", 
		};
	}
}
