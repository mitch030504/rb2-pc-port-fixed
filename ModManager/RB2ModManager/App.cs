using System;
using System.Collections.Generic;
using System.IO;
using System.Threading.Tasks;
using Avalonia;
using Avalonia.Controls;
using Avalonia.Controls.ApplicationLifetimes;
using Avalonia.Media;
using Avalonia.Media.Imaging;
using Avalonia.Styling;
using Avalonia.Themes.Fluent;

namespace RB2ModManager;

public sealed class App : Application
{
	public static readonly Color Accent = Color.FromArgb(byte.MaxValue, 241, 84, 50);

	public static readonly Color AccentHot = Color.FromArgb(byte.MaxValue, byte.MaxValue, 145, 91);

	public static readonly Color Panel = Color.FromArgb(224, 21, 10, 14);

	public static readonly Color PanelBorder = Color.FromArgb(48, byte.MaxValue, 129, 90);

	public static readonly Color ControlFill = Color.FromArgb(220, 31, 22, 27);

	public override void Initialize()
	{
		RequestedThemeVariant = ThemeVariant.Dark;
		Styles.Add(new FluentTheme());
		foreach (var (key, color2) in new Dictionary<string, Color>
		{
			["SystemAccentColor"] = Accent,
			["SystemAccentColorLight1"] = AccentHot,
			["SystemAccentColorLight2"] = AccentHot,
			["SystemAccentColorDark1"] = Accent
		})
		{
			Resources[key] = color2;
		}
		Brush("ComboBoxBackground", ControlFill);
		Brush("ComboBoxBackgroundPointerOver", Color.FromArgb(235, 44, 28, 33));
		Brush("ComboBoxBackgroundPressed", Color.FromArgb(235, 52, 30, 34));
		Brush("ComboBoxBackgroundFocused", ControlFill);
		Brush("ComboBoxBackgroundUnfocused", ControlFill);
		Brush("ComboBoxBorderBrush", Color.FromArgb(60, byte.MaxValue, 129, 90));
		Brush("ComboBoxBorderBrushPointerOver", Color.FromArgb(90, byte.MaxValue, 129, 90));
		Brush("ComboBoxBorderBrushPressed", Color.FromArgb(110, byte.MaxValue, 129, 90));
		Brush("ComboBoxDropDownBackground", Color.FromArgb(byte.MaxValue, 26, 14, 18));
		Brush("ComboBoxDropDownBorderBrush", Color.FromArgb(70, 241, 84, 50));
		Brush("ComboBoxItemBackgroundSelected", Color.FromArgb(90, 241, 84, 50));
		Brush("ComboBoxItemBackgroundSelectedPointerOver", Color.FromArgb(120, 241, 84, 50));
		Brush("ComboBoxItemBackgroundPointerOver", Color.FromArgb(50, byte.MaxValue, byte.MaxValue, byte.MaxValue));
		Brush("ToggleSwitchFillOn", Accent);
		Brush("ToggleSwitchFillOnPointerOver", AccentHot);
		Brush("ToggleSwitchFillOnPressed", Accent);
		Brush("ToggleSwitchFillOff", Color.FromArgb(220, 31, 22, 27));
		Brush("ToggleSwitchStrokeOff", Color.FromArgb(120, byte.MaxValue, byte.MaxValue, byte.MaxValue));
		Brush("ButtonBackgroundPointerOver", Color.FromArgb(200, 40, 24, 29));
		Brush("ButtonBackgroundPressed", Color.FromArgb(220, 52, 30, 34));
		Brush("ButtonBorderBrushPointerOver", Color.FromArgb(70, byte.MaxValue, 129, 90));
		Brush("ButtonForegroundPointerOver", Colors.White);
		Brush("ButtonForegroundPressed", Colors.White);
		Brush("TextControlBackground", ControlFill);
		Brush("TextControlBackgroundPointerOver", Color.FromArgb(235, 44, 28, 33));
		Brush("TextControlBackgroundFocused", Color.FromArgb(byte.MaxValue, 31, 22, 27));
		Brush("TextControlBorderBrush", Color.FromArgb(60, byte.MaxValue, 129, 90));
		Brush("TextControlBorderBrushPointerOver", Color.FromArgb(90, byte.MaxValue, 129, 90));
		Brush("TextControlBorderBrushFocused", Accent);
		Brush("TextControlForegroundFocused", Colors.White);
		Brush("CheckBoxCheckBackgroundFillChecked", Accent);
		Brush("CheckBoxCheckBackgroundFillCheckedPointerOver", AccentHot);
		Brush("CheckBoxCheckBackgroundStrokeChecked", Accent);
		Brush("SystemControlFocusVisualPrimaryBrush", AccentHot);
		Brush("SystemControlFocusVisualSecondaryBrush", Color.FromArgb(160, 20, 8, 12));
		void Brush(string key2, Color color3)
		{
			Resources[key2] = new SolidColorBrush(color3);
		}
	}

	public override void OnFrameworkInitializationCompleted()
	{
		IApplicationLifetime applicationLifetime = ApplicationLifetime;
		IClassicDesktopStyleApplicationLifetime desktop = applicationLifetime as IClassicDesktopStyleApplicationLifetime;
		if (desktop != null)
		{
			MainWindow window = new MainWindow(Program.GameFolder, Program.OpenFiles, Program.PreviewPath != null);
			string path = Program.PreviewPath;
			if (path != null)
			{
				window.ShowInTaskbar = false;
				window.WindowStartupLocation = WindowStartupLocation.Manual;
				window.Position = new PixelPoint(-20000, -20000);
				window.Opened += async (object? _, EventArgs _) =>
				{
					await window.PrepareForPreview(Program.PreviewPage);
					await Task.Delay(600);
					RenderPreview(window, path);
					desktop.Shutdown();
				};
			}
			desktop.MainWindow = window;
		}
		base.OnFrameworkInitializationCompleted();
	}

	private static void RenderPreview(MainWindow window, string path)
	{
		Control control = (Control)window.Content;
		Size size = control.Bounds.Size;
		using RenderTargetBitmap renderTargetBitmap = new RenderTargetBitmap(new PixelSize((int)size.Width, (int)size.Height));
		renderTargetBitmap.Render(control);
		Directory.CreateDirectory(Path.GetDirectoryName(path));
		renderTargetBitmap.Save(path);
	}
}
