using System;
using System.Globalization;
using Avalonia.Input;

namespace RB2Launcher;

public static class KeyNames
{
	private static readonly string[] Named = new string[56]
	{
		"Space", "Shift", "Control", "Enter", "Backspace", "Up", "Down", "Left", "Right", "Tab",
		"Escape", "CapsLock", "Insert", "Delete", "Home", "End", "PageUp", "PageDown", "F1", "F2",
		"F3", "F4", "F5", "F6", "F7", "F8", "F9", "F11", "F12", "Numpad0",
		"Numpad1", "Numpad2", "Numpad3", "Numpad4", "Numpad5", "Numpad6", "Numpad7", "Numpad8", "Numpad9", "NumpadMultiply",
		"NumpadAdd", "NumpadSubtract", "NumpadDecimal", "NumpadDivide", "Semicolon", "Equals", "Comma", "Minus", "Period", "Slash",
		"Backquote", "LeftBracket", "Backslash", "RightBracket", "Quote", "IntlBackslash"
	};

	public static string? Normalize(string value)
	{
		string trimmed = value.Trim();
		if (trimmed.Length == 1 && char.IsAsciiLetterOrDigit(trimmed[0]))
		{
			return trimmed.ToUpperInvariant();
		}
		if (trimmed.Equals("ctrl", StringComparison.OrdinalIgnoreCase))
		{
			return "Control";
		}
		string text = Array.Find(Named, (string n) => n.Equals(trimmed, StringComparison.OrdinalIgnoreCase));
		if (text != null)
		{
			return text;
		}
		if (trimmed.Length == 5 && trimmed.StartsWith("VK_", StringComparison.OrdinalIgnoreCase) && int.TryParse(trimmed.Substring(3), NumberStyles.HexNumber, null, out var result) && result > 6 && result <= 254 && result != 18 && result != 121 && result != 164 && result != 165)
		{
			return $"VK_{result:X2}";
		}
		return null;
	}

	public static string? FromKey(Key key)
	{
		switch (key)
		{
		case Key.A:
		case Key.B:
		case Key.C:
		case Key.D:
		case Key.E:
		case Key.F:
		case Key.G:
		case Key.H:
		case Key.I:
		case Key.J:
		case Key.K:
		case Key.L:
		case Key.M:
		case Key.N:
		case Key.O:
		case Key.P:
		case Key.Q:
		case Key.R:
		case Key.S:
		case Key.T:
		case Key.U:
		case Key.V:
		case Key.W:
		case Key.X:
		case Key.Y:
		case Key.Z:
			return ((char)(65 + (key - 44))).ToString();
		case Key.D0:
		case Key.D1:
		case Key.D2:
		case Key.D3:
		case Key.D4:
		case Key.D5:
		case Key.D6:
		case Key.D7:
		case Key.D8:
		case Key.D9:
			return ((char)(48 + (key - 34))).ToString();
		case Key.NumPad0:
		case Key.NumPad1:
		case Key.NumPad2:
		case Key.NumPad3:
		case Key.NumPad4:
		case Key.NumPad5:
		case Key.NumPad6:
		case Key.NumPad7:
		case Key.NumPad8:
		case Key.NumPad9:
			return $"Numpad{(int)(key - 74)}";
		case Key.F1:
		case Key.F2:
		case Key.F3:
		case Key.F4:
		case Key.F5:
		case Key.F6:
		case Key.F7:
		case Key.F8:
		case Key.F9:
			return $"F{(int)(key - 90 + 1)}";
		case Key.F11:
			return "F11";
		case Key.F12:
			return "F12";
		case Key.Space:
			return "Space";
		case Key.LeftShift:
		case Key.RightShift:
			return "Shift";
		case Key.LeftCtrl:
		case Key.RightCtrl:
			return "Control";
		case Key.Return:
			return "Enter";
		case Key.Back:
			return "Backspace";
		case Key.Up:
			return "Up";
		case Key.Down:
			return "Down";
		case Key.Left:
			return "Left";
		case Key.Right:
			return "Right";
		case Key.Tab:
			return "Tab";
		case Key.CapsLock:
			return "CapsLock";
		case Key.Insert:
			return "Insert";
		case Key.Delete:
			return "Delete";
		case Key.Home:
			return "Home";
		case Key.End:
			return "End";
		case Key.PageUp:
			return "PageUp";
		case Key.PageDown:
			return "PageDown";
		case Key.Multiply:
			return "NumpadMultiply";
		case Key.Add:
			return "NumpadAdd";
		case Key.Subtract:
			return "NumpadSubtract";
		case Key.Decimal:
			return "NumpadDecimal";
		case Key.Divide:
			return "NumpadDivide";
		case Key.OemSemicolon:
			return "Semicolon";
		case Key.OemPlus:
			return "Equals";
		case Key.OemComma:
			return "Comma";
		case Key.OemMinus:
			return "Minus";
		case Key.OemPeriod:
			return "Period";
		case Key.OemQuestion:
			return "Slash";
		case Key.OemTilde:
			return "Backquote";
		case Key.OemOpenBrackets:
			return "LeftBracket";
		case Key.OemPipe:
			return "Backslash";
		case Key.OemCloseBrackets:
			return "RightBracket";
		case Key.OemQuotes:
			return "Quote";
		case Key.OemBackslash:
			return "IntlBackslash";
		case Key.AbntC1:
			return "VK_C1";
		case Key.AbntC2:
			return "VK_C2";
		default:
			return null;
		}
	}

	public static string Display(string name)
	{
		switch (name)
		{
		case "Control":
			return "Ctrl";
		case "Backspace":
			return "Backspace";
		case "Up":
			return "↑";
		case "Down":
			return "↓";
		case "Left":
			return "←";
		case "Right":
			return "→";
		case "Escape":
			return "Esc";
		case "CapsLock":
			return "Caps Lock";
		case "PageUp":
			return "Page Up";
		case "PageDown":
			return "Page Down";
		case "Semicolon":
			return ";";
		case "Equals":
			return "=";
		case "Comma":
			return ",";
		case "Minus":
			return "-";
		case "Period":
			return ".";
		case "Slash":
			return "/";
		case "Backquote":
			return "`";
		case "LeftBracket":
			return "[";
		case "Backslash":
			return "\\";
		case "RightBracket":
			return "]";
		case "Quote":
			return "'";
		case "IntlBackslash":
			return "\\ (ISO)";
		case "VK_C1":
			return "/ (ABNT)";
		case "VK_C2":
			return ". (ABNT)";
		default:
			if (name.StartsWith("Numpad", StringComparison.Ordinal) && name.Length == 7)
			{
				return $"Num {name[6]}";
			}
			return name switch
			{
				"NumpadMultiply" => "Num *", 
				"NumpadAdd" => "Num +", 
				"NumpadSubtract" => "Num -", 
				"NumpadDecimal" => "Num .", 
				"NumpadDivide" => "Num /", 
				_ => name, 
			};
		}
	}
}
