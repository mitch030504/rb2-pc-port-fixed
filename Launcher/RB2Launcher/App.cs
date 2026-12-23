using System.Collections.Generic;
using System.IO;
using Avalonia;
using Avalonia.Controls;
using Avalonia.Controls.ApplicationLifetimes;
using Avalonia.Media;
using Avalonia.Media.Imaging;
using Avalonia.Styling;
using Avalonia.Themes.Fluent;
using Avalonia.Threading;

namespace RB2Launcher;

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
		Brush("ComboBoxBackgroundDisabled", Color.FromArgb(150, 31, 22, 27));
		Brush("ComboBoxBorderBrush", Colors.Transparent);
		Brush("ComboBoxBorderBrushDisabled", Colors.Transparent);
		Brush("ComboBoxBorderBrushPointerOver", Color.FromArgb(70, byte.MaxValue, 129, 90));
		Brush("ComboBoxBorderBrushPressed", Color.FromArgb(90, byte.MaxValue, 129, 90));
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
			MainWindow window = new MainWindow(Program.PreviewPath != null);
			string path = Program.PreviewPath;
			if (path != null)
			{
				Dispatcher.UIThread.Post(() =>
				{
					RenderPreview(window, path);
					desktop.Shutdown();
				}, DispatcherPriority.Background);
			}
			else
			{
				desktop.MainWindow = window;
			}
		}
		base.OnFrameworkInitializationCompleted();
	}

	private static void RenderPreview(MainWindow window, string path)
	{
		if (Program.PreviewAbout)
		{
			window.ShowAboutForPreview();
		}
		if (Program.PreviewUpdate)
		{
			window.ShowUpdateForPreview();
		}
		if (Program.PreviewInstall)
		{
			window.ShowInstallForPreview();
		}
		if (Program.PreviewNewSave)
		{
			window.ShowNewSaveForPreview();
		}
		if (Program.PreviewUnlock)
		{
			window.ShowUnlockForPreview();
		}
		if (Program.PreviewExtras)
		{
			window.ShowExtrasForPreview();
		}
		if (Program.PreviewInput)
		{
			window.ShowInputForPreview(Program.PreviewController, Program.PreviewPlayStation);
		}
		Control control = (Control)window.Content;
		Size size = new Size(window.Width, window.Height);
		control.Measure(size);
		control.Arrange(new Rect(size));
		using RenderTargetBitmap renderTargetBitmap = new RenderTargetBitmap(new PixelSize((int)size.Width, (int)size.Height));
		renderTargetBitmap.Render(control);
		Directory.CreateDirectory(Path.GetDirectoryName(path));
		renderTargetBitmap.Save(path);
	}
}
