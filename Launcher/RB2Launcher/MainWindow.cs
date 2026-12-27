using RB2ModCore;
using System;
using System.Collections.Generic;
using System.ComponentModel;
using System.Diagnostics;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Net.Http;
using System.Runtime.InteropServices;
using System.Security.Cryptography;
using System.Threading.Tasks;
using Avalonia;
using Avalonia.Animation;
using Avalonia.Animation.Easings;
using Avalonia.Controls;
using Avalonia.Controls.Chrome;
using Avalonia.Controls.Documents;
using Avalonia.Controls.Shapes;
using Avalonia.Input;
using Avalonia.Interactivity;
using Avalonia.Layout;
using Avalonia.LogicalTree;
using Avalonia.Media;
using Avalonia.Media.Imaging;
using Avalonia.Media.Transformation;
using Avalonia.Platform;
using Avalonia.Platform.Storage;
using Avalonia.Threading;

namespace RB2Launcher;

public sealed class MainWindow : Window
{
	private enum UpdateKind
	{
		None,
		Launcher,
		Game,
		Content,
		Page
	}

	private const double DesignWidth = 1160.0;

	private const double DesignHeight = 708.0;

	private const double TitleBarHeight = 32.0;

	private static readonly IBrush AccentBrush = new SolidColorBrush(App.Accent);

	private static readonly IBrush AccentHotBrush = new SolidColorBrush(App.AccentHot);

	private static readonly IBrush SuccessBrush = new SolidColorBrush(Color.FromArgb(byte.MaxValue, 126, 224, 129));

	private static readonly IBrush WarningBrush = new SolidColorBrush(Color.FromArgb(byte.MaxValue, byte.MaxValue, 120, 96));

	private static readonly FontFamily InterFont = new FontFamily("fonts:Inter#Inter");

	private readonly bool preview;

	private readonly Image backgroundPicture = new Image { Stretch = Stretch.UniformToFill, Opacity = 0.7 };

	private readonly Border logoPlace = new Border { Width = 330.0, Height = 112.0, HorizontalAlignment = HorizontalAlignment.Left };

	private readonly GraphicsSettingsService settingsService = new GraphicsSettingsService();

	private readonly GamepadInput gamepad = new GamepadInput();

	private readonly ComboBox displayCombo = new ComboBox();

	private readonly ComboBox modeCombo = new ComboBox();

	private readonly ComboBox windowResolutionCombo = new ComboBox();

	private readonly ComboBox internalResolutionCombo = new ComboBox();

	private readonly ComboBox msaaCombo = new ComboBox();

	private readonly ToggleSwitch vsyncToggle = new ToggleSwitch();

	private readonly ToggleSwitch logToggle = new ToggleSwitch();

	private readonly TextBlock statusText = new TextBlock();

	private readonly TextBlock controllerHint = new TextBlock();

	private readonly Grid overlayHost = new Grid
	{
		IsVisible = false
	};

	private readonly TextBlock newsTitle = new TextBlock();

	private readonly StackPanel newsList = new StackPanel();

	private readonly Border updateRow = new Border();

	private readonly TextBlock updateText = new TextBlock();

	private readonly ProgressBar updateProgress = new ProgressBar();

	private readonly List<DisplayOption> displays = new List<DisplayOption>();

	private readonly List<ResolutionOption> windowResolutions = new List<ResolutionOption>();

	private readonly List<ResolutionOption> internalResolutions;

	private readonly List<MsaaOption> msaaOptions;

	private UpdateManifest? manifest;

	private UpdateService.NativeRelease? nativeRelease;

	private UpdateKind updateKind;

	private const string DiscordInvite = "https://discord.gg/vtRWZEJ7fV";

	private Button discordButton;

	private Button youtubeButton;

	private Button patreonButton;

	private Button updateButton;

	private Button chooseFileButton;

	private Button checkUpdatesButton;

	private Button modsButton;

	private Button unlockButton;

	private DispatcherTimer? packageWatch;

	private string? readyPackage;

	private bool packageSearching;

	private Button aboutButton;

	private Button resetButton;

	private Button saveButton;

	private Button playButton;

	private List<Control[]> navigationRows;

	private Control[] topRow;

	private List<Control[]> footerRows;

	private List<Control> dialogTargets;

	private TaskCompletionSource? dialogClosed;

	private ComboBox? gamepadDropDown;

	private int gamepadDropDownOriginal;

	private LauncherSettings settings;

	private bool populating;

	private bool launching;

	private bool updating;

	private bool gameNeedsBrowser;

	private const double InputBodyHeight = 334.0;

	private static readonly IBrush CapFill = new SolidColorBrush(App.ControlFill);

	private static readonly IBrush CapBorder = new SolidColorBrush(Color.FromArgb(40, byte.MaxValue, byte.MaxValue, byte.MaxValue));

	private readonly InputSettings input;

	private int cardTab;

	private bool inputTab => cardTab == 1;

	private Grid extrasBody = new Grid();

	private ScrollViewer extrasPage = new ScrollViewer { MaxHeight = 370, HorizontalScrollBarVisibility = Avalonia.Controls.Primitives.ScrollBarVisibility.Disabled };

	private readonly List<Control[]> extrasRows = new List<Control[]>();

	private Button extrasTabButton;

	private bool controllerTab;

	private Panel graphicsBody;

	private Panel inputBody;

	private Panel keyboardPage;

	private Panel controllerPage;

	private StackPanel graphicsActions;

	private StackPanel inputActions;

	private TextBlock cardSubtitle;

	private Control inputTopBar;

	private Button graphicsTabButton;

	private Button inputTabButton;

	private Button keyboardTabButton;

	private Button controllerTabButton;

	private Button xboxIconsButton;

	private Button playStationIconsButton;

	private Button inputResetButton;

	private readonly Dictionary<string, Button> keyCaps;

	private readonly Dictionary<PadButton, Button> padCaps;

	private readonly List<Control[]> keyboardRows;

	private readonly List<Control[]> controllerRows;

	private List<Control[]> graphicsRows;

	private string? capturingKey;

	private PadButton? capturingPad;

	private ushort padHeldAtCapture;

	private DispatcherTimer? captureTimeout;

	private static readonly Color XboxA = Color.FromRgb(96, 186, 72);

	private static readonly Color XboxB = Color.FromRgb(225, 62, 52);

	private static readonly Color XboxX = Color.FromRgb(46, 128, 230);

	private static readonly Color XboxY = Color.FromRgb(240, 190, 30);

	private static readonly Color PsCross = Color.FromRgb(124, 170, 238);

	private static readonly Color PsCircle = Color.FromRgb(240, 96, 96);

	private static readonly Color PsSquare = Color.FromRgb(232, 140, 205);

	private static readonly Color PsTriangle = Color.FromRgb(70, 205, 170);

	private static readonly IBrush GlyphDark = new SolidColorBrush(Color.FromArgb(byte.MaxValue, 32, 28, 32));

	private static readonly IBrush GlyphEdge = new SolidColorBrush(Color.FromArgb(120, byte.MaxValue, byte.MaxValue, byte.MaxValue));

	private readonly Border installRow;

	private readonly TextBlock installText;

	private readonly TextBlock installHint;

	private readonly ProgressBar installProgress;

	private Button installIsoButton;

	private Button installFolderButton;

	private string? installError;

	private static readonly string? InstallTestSource = Environment.GetEnvironmentVariable("RB2_INSTALL_TEST_CLICK");

	private static readonly string? SaveChoiceTest = Environment.GetEnvironmentVariable("RB2_SAVE_CHOICE_TEST");

	private static string VersionText => "Version " + UpdateService.CurrentVersion.ToString(3);

	private bool DialogOpen => overlayHost.IsVisible;

	private static string AssetsFolder => System.IO.Path.Combine(LauncherEnvironment.InstallRoot, "assets");

	private static bool HasCompletedSave
	{
		get
		{
			if (!File.Exists(System.IO.Path.Combine(AssetsFolder, "DB_SAVE.completed")))
			{
				return File.Exists(System.IO.Path.Combine(AssetsFolder, "DB_SAVE.default"));
			}
			return true;
		}
	}

	public MainWindow(bool preview = false)
	{
		int num = 4;
		List<ResolutionOption> list = new List<ResolutionOption>(num);
		CollectionsMarshal.SetCount(list, num);
		Span<ResolutionOption> span = CollectionsMarshal.AsSpan(list);
		span[0] = new ResolutionOption(1280u, 720u, "Native 720p  ·  1280 × 720");
		span[1] = new ResolutionOption(1920u, 1080u, "Full HD 1080p  ·  1.5×  ·  1920 × 1080");
		span[2] = new ResolutionOption(2560u, 1440u, "QHD 1440p  ·  2×  ·  2560 × 1440");
		span[3] = new ResolutionOption(3840u, 2160u, "4K UHD  ·  3×  ·  3840 × 2160");
		internalResolutions = list;
		if (LauncherEnvironment.IsNative)
		{
			list.Insert(0, new ResolutionOption(960u, 540u, "qHD 540p  ·  0.75×  ·  960 × 540"));
			list.Add(new ResolutionOption(5120u, 2880u, "5K  ·  4×  ·  5120 × 2880"));
		}
		num = 4;
		List<MsaaOption> list2 = new List<MsaaOption>(num);
		CollectionsMarshal.SetCount(list2, num);
		Span<MsaaOption> span2 = CollectionsMarshal.AsSpan(list2);
		span2[0] = new MsaaOption(1u, "Off");
		span2[1] = new MsaaOption(2u, "MSAA 2×");
		span2[2] = new MsaaOption(4u, "MSAA 4×");
		span2[3] = new MsaaOption(8u, "MSAA 8×");
		msaaOptions = LauncherEnvironment.IsNative ? [new MsaaOption(1u, "Off"), new MsaaOption(2u, "FXAA"), new MsaaOption(4u, "FXAA, stronger")] : list2;
		navigationRows = new List<Control[]>();
		topRow = Array.Empty<Control>();
		footerRows = new List<Control[]>();
		dialogTargets = new List<Control>();
		input = InputSettings.Load();
		keyCaps = new Dictionary<string, Button>();
		padCaps = new Dictionary<PadButton, Button>();
		keyboardRows = new List<Control[]>();
		controllerRows = new List<Control[]>();
		graphicsRows = new List<Control[]>();
		installRow = new Border();
		installText = new TextBlock();
		installHint = new TextBlock();
		installProgress = new ProgressBar();
		this.preview = preview;
		if (!string.IsNullOrEmpty(Environment.GetEnvironmentVariable("RB2_INSTALL_TEST_CLICK")))
		{
			ShowActivated = false;
		}
		Title = "Dragon Ball: Raging Blast 2 Launcher";
		FontFamily = InterFont;
		Background = new SolidColorBrush(Color.FromArgb(byte.MaxValue, 9, 4, 7));
		CanResize = false;
		WindowStartupLocation = WindowStartupLocation.CenterScreen;
		bool flag = !LauncherEnvironment.IsWine && !preview;
		if (flag)
		{
			ExtendClientAreaToDecorationsHint = true;
			ExtendClientAreaTitleBarHeightHint = 32.0;
			WindowDrawnDecorations.SetTitleBarDecorations(this, TitleBarDecorations.MinimizeButton | TitleBarDecorations.CloseButton);
		}
		Width = 1160.0;
		Height = 708.0 + ((flag | preview) ? 32.0 : 0.0);
		if (!string.IsNullOrEmpty(Environment.GetEnvironmentVariable("RB2_INSTALL_TEST_CLICK")))
		{
			WindowState = WindowState.Minimized;
		}
		if (LauncherEnvironment.IsSteamDeck && !preview)
		{
			WindowDecorations = WindowDecorations.None;
			WindowState = WindowState.FullScreen;
		}
		LoadDisplays();
		settings = settingsService.Load();
		bool flag2 = !settingsService.ConfigExists;
		if (flag2)
		{
			settings = RecommendedSettings(settings.DiagnosticLog);
		}
		if (LauncherEnvironment.IsNative)
		{
			NativeSettings.Load(LauncherEnvironment.InstallRoot, settings, input);
		}
		Content = BuildShell(flag | preview);
		PopulateControls();
		ReportEnvironment(flag2);
		if (!preview)
		{
			DispatcherTimer timer = new DispatcherTimer(TimeSpan.FromMilliseconds(16L, 0L), DispatcherPriority.Input, (object? _, EventArgs _) =>
			{
				PollGamepad();
			});
			Opened += (object? _, EventArgs _) =>
			{
				timer.Start();
				playButton.Focus();
				RefreshInstallState();
				RunInstallTestIfAsked();
				CheckForUpdates();
				HideHomeInLogs();
			};
			Closed += (object? _, EventArgs _) =>
			{
				timer.Stop();
			};
			KeyDown += OnKeyDown;
			AddHandler(InputElement.KeyDownEvent, OnCaptureKeyDown, RoutingStrategies.Tunnel);
		}
	}

	/// <summary>The game's own pictures, once the player's disc is known; until then plain colours and text.</summary>
	private void ShowArtwork()
	{
		string root = LauncherEnvironment.InstallRoot;
		GameInstaller.SaveArtwork(root);
		logoPlace.Child = new TextBlock
		{
			Text = "DRAGON BALL\nRAGING BLAST 2",
			FontSize = 34.0,
			FontWeight = FontWeight.Black,
			VerticalAlignment = VerticalAlignment.Center,
			Margin = new Thickness(8.0, 0.0, 0.0, 0.0)
		};
		try
		{
			if (NativeGame.Picture(root, "icon.png") is string icon) Icon = new WindowIcon(icon);
			if (NativeGame.Picture(root, "background.jpg") is string background) backgroundPicture.Source = new Bitmap(background);
			if (NativeGame.Picture(root, "logo.bgra") is string logo && File.ReadAllBytes(logo) is { Length: DiscArt.LogoWidth * DiscArt.LogoHeight * 4 } pixels)
			{
				GCHandle pinned = GCHandle.Alloc(pixels, GCHandleType.Pinned);
				try
				{
					Bitmap whole = new(PixelFormat.Bgra8888, AlphaFormat.Unpremul, pinned.AddrOfPinnedObject(), new PixelSize(DiscArt.LogoWidth, DiscArt.LogoHeight), new Vector(96.0, 96.0), DiscArt.LogoWidth * 4);
					logoPlace.Child = new Image { Source = new CroppedBitmap(whole, new PixelRect(8, 52, 494, 156)), Stretch = Stretch.Uniform };  // the rest is empty
				}
				finally
				{
					pinned.Free();
				}
			}
		}
		catch (Exception error) when (error is IOException or UnauthorizedAccessException or ArgumentException)
		{
			UpdateService.LogUpdateError("pictures from the disc", "artwork", error);
		}
	}

	private Control BuildShell(bool titleRow)
	{
		Grid grid = new Grid
		{
			Background = Background
		};
		TextElement.SetForeground(grid, Brushes.White);
		grid.RowDefinitions.Add(new RowDefinition(titleRow ? GridLength.Auto : new GridLength(0.0)));
		grid.RowDefinitions.Add(new RowDefinition(GridLength.Star));
		Panel panel = new Panel
		{
			ClipToBounds = true,
			IsHitTestVisible = false
		};
		Grid.SetRowSpan(panel, 2);
		panel.Children.Add(backgroundPicture);
		panel.Children.Add(new Border
		{
			Background = new LinearGradientBrush
			{
				StartPoint = new RelativePoint(0.5, 0.0, RelativeUnit.Relative),
				EndPoint = new RelativePoint(0.5, 1.0, RelativeUnit.Relative),
				GradientStops = 
				{
					new GradientStop(Color.FromArgb(130, 7, 3, 6), 0.0),
					new GradientStop(Color.FromArgb(0, 7, 3, 6), 0.3),
					new GradientStop(Color.FromArgb(30, 7, 3, 6), 0.58),
					new GradientStop(Color.FromArgb(236, 7, 3, 6), 1.0)
				}
			}
		});
		panel.Children.Add(new Border
		{
			Background = new LinearGradientBrush
			{
				StartPoint = new RelativePoint(0.0, 0.5, RelativeUnit.Relative),
				EndPoint = new RelativePoint(1.0, 0.5, RelativeUnit.Relative),
				GradientStops = 
				{
					new GradientStop(Color.FromArgb(170, 7, 3, 6), 0.0),
					new GradientStop(Color.FromArgb(0, 12, 5, 8), 0.5)
				}
			}
		});
		panel.Children.Add(BuildStarField());
		grid.Children.Add(panel);
		if (titleRow)
		{
			StackPanel stackPanel = new StackPanel
			{
				Orientation = Orientation.Horizontal,
				Spacing = 8.0,
				Height = 32.0,
				Margin = new Thickness(14.0, 0.0, 0.0, 0.0),
				HorizontalAlignment = HorizontalAlignment.Left,
				IsHitTestVisible = false
			};
			stackPanel.Children.Add(new TextBlock
			{
				Text = "DRAGON BALL: RAGING BLAST 2",
				FontSize = 12.0,
				FontWeight = FontWeight.DemiBold,
				VerticalAlignment = VerticalAlignment.Center
			});
			stackPanel.Children.Add(new TextBlock
			{
				Text = "PC Port Launcher",
				FontSize = 12.0,
				Opacity = 0.7,
				VerticalAlignment = VerticalAlignment.Center
			});
			grid.Children.Add(stackPanel);
		}
		Grid grid2 = new Grid
		{
			Margin = new Thickness(36.0, 0.0, 36.0, 24.0)
		};
		grid2.RowDefinitions.Add(new RowDefinition(GridLength.Auto));
		grid2.RowDefinitions.Add(new RowDefinition(GridLength.Star));
		grid2.RowDefinitions.Add(new RowDefinition(GridLength.Auto));
		grid2.Children.Add(BuildTopBar());
		Grid grid3 = new Grid
		{
			Margin = new Thickness(0.0, 6.0, 0.0, 12.0)
		};
		grid3.ColumnDefinitions.Add(new ColumnDefinition(GridLength.Auto));
		grid3.ColumnDefinitions.Add(new ColumnDefinition(GridLength.Star));
		grid3.Children.Add(BuildSettingsCard());
		Control control = BuildNews();
		Grid.SetColumn(control, 1);
		grid3.Children.Add(control);
		Grid.SetRow(grid3, 1);
		grid2.Children.Add(grid3);
		Control control2 = BuildBottomBar();
		Grid.SetRow(control2, 2);
		grid2.Children.Add(control2);
		Panel panel2 = new Panel
		{
			Width = 1160.0,
			Height = 708.0
		};
		panel2.Children.Add(grid2);
		Viewbox viewbox = new Viewbox
		{
			Stretch = Stretch.Uniform,
			StretchDirection = StretchDirection.Both,
			Child = panel2
		};
		Grid.SetRow(viewbox, 1);
		grid.Children.Add(viewbox);
		overlayHost.Background = new SolidColorBrush(Color.FromArgb(150, 0, 0, 0));
		Grid.SetRowSpan(overlayHost, 2);
		grid.Children.Add(overlayHost);
		topRow = new Control[7] { discordButton, checkUpdatesButton, modsButton, youtubeButton, patreonButton, aboutButton, unlockButton };
		int num = 8;
		List<Control[]> list = new List<Control[]>(num);
		CollectionsMarshal.SetCount(list, num);
		Span<Control[]> span = CollectionsMarshal.AsSpan(list);
		span[0] = new Control[2] { resetButton, saveButton };
		span[1] = new Control[1] { displayCombo };
		span[2] = new Control[1] { modeCombo };
		span[3] = new Control[1] { windowResolutionCombo };
		span[4] = new Control[1] { internalResolutionCombo };
		span[5] = new Control[1] { msaaCombo };
		span[6] = new Control[1] { vsyncToggle };
		span[7] = new Control[1] { logToggle };
		graphicsRows = list;
		num = 2;
		list = new List<Control[]>(num);
		CollectionsMarshal.SetCount(list, num);
		Span<Control[]> span2 = CollectionsMarshal.AsSpan(list);
		span2[0] = new Control[2] { updateButton, chooseFileButton };
		span2[1] = new Control[1] { playButton };
		footerRows = list;
		ShowTab(0);
		return grid;
	}

	private Control BuildTopBar()
	{
		Grid grid = new Grid
		{
			Margin = new Thickness(0.0, 6.0, 0.0, 0.0)
		};
		grid.ColumnDefinitions.Add(new ColumnDefinition(GridLength.Star));
		grid.ColumnDefinitions.Add(new ColumnDefinition(GridLength.Auto));
		StackPanel stackPanel = new StackPanel
		{
			Spacing = 2.0,
			HorizontalAlignment = HorizontalAlignment.Left
		};
		stackPanel.Children.Add(logoPlace);
		ShowArtwork();
		stackPanel.Children.Add(new TextBlock
		{
			Text = "THE LEGEND RETURNS — NOW BUILT FOR PC",
			LetterSpacing = 1.7,
			FontSize = 11.0,
			FontWeight = FontWeight.DemiBold,
			Foreground = AccentHotBrush,
			Margin = new Thickness(8.0, -3.0, 0.0, 0.0)
		});
		grid.Children.Add(stackPanel);
		StackPanel stackPanel2 = new StackPanel
		{
			Orientation = Orientation.Horizontal,
			Spacing = 8.0,
			VerticalAlignment = VerticalAlignment.Top,
			Margin = new Thickness(0.0, 4.0, 0.0, 0.0)
		};
		discordButton = GhostButton("Join Discord", Icons.Discord, (object? _, RoutedEventArgs _) =>
		{
			OpenLink("https://discord.gg/vtRWZEJ7fV");
		});
		discordButton.Content = ButtonContent(Icons.Discord, "Join Discord", 18.0, 0.8, filled: true);
		discordButton.Height = 44.0;
		discordButton.MinWidth = 0.0;
		discordButton.FontWeight = FontWeight.DemiBold;
		discordButton.Background = new SolidColorBrush(Color.FromArgb(byte.MaxValue, 88, 101, 242));
		discordButton.BorderBrush = new SolidColorBrush(Color.FromArgb(90, byte.MaxValue, byte.MaxValue, byte.MaxValue));
		ToolTip.SetTip(discordButton, "Join the community on Discord: news, help and mods");
		youtubeButton = IconButton(Icons.YouTube, "YouTube", filled: true, (object? _, RoutedEventArgs _) =>
		{
			OpenLink("https://www.youtube.com/@KeepTryin");
		});
		patreonButton = IconButton(Icons.Patreon, "Patreon", filled: true, (object? _, RoutedEventArgs _) =>
		{
			OpenLink("https://www.patreon.com/KeepTryin");
		});
		aboutButton = IconButton(Icons.Info, "About", filled: false, (object? _, RoutedEventArgs _) =>
		{
			ShowAbout();
		});
		unlockButton = GhostButton("Unlock All", Icons.Unlock, (object? _, RoutedEventArgs _) =>
		{
			UnlockEverythingClicked();
		});
		ToolTip.SetTip(unlockButton, LauncherEnvironment.IsNative ? "Unlock all characters, attacks, stages and the rest in your save (a backup is kept)" : "Switch to a completed save with everything unlocked (yours is kept as a backup)");
		unlockButton.Height = 44.0;
		unlockButton.MinWidth = 0.0;
		unlockButton.FontSize = 13.0;
		unlockButton.Background = Brushes.Transparent;
		unlockButton.BorderBrush = new SolidColorBrush(Color.FromArgb(14, byte.MaxValue, byte.MaxValue, byte.MaxValue));
		unlockButton.Opacity = 0.55;
		checkUpdatesButton = GhostButton("Check for Updates", Icons.Sync, (object? _, RoutedEventArgs _) =>
		{
			CheckUpdatesClicked();
		});
		checkUpdatesButton.Height = 44.0;
		checkUpdatesButton.IsVisible = !UpdateService.UpdatedByRecompLauncher;
		// Questions about this version are not for the original port's community. The About page names and links its author.
		discordButton.IsVisible = youtubeButton.IsVisible = patreonButton.IsVisible = !LauncherEnvironment.IsNative;
		stackPanel2.Children.Add(discordButton);
		stackPanel2.Children.Add(checkUpdatesButton);
		modsButton = GhostButton("Mods", Icons.Puzzle, (object? _, RoutedEventArgs _) =>
		{
			OpenModManager();
		});
		modsButton.Height = 44.0;
		modsButton.MinWidth = 0.0;
		ToolTip.SetTip(modsButton, "Mod Manager: install mods and keep their character IDs apart");
		stackPanel2.Children.Add(modsButton);
		stackPanel2.Children.Add(youtubeButton);
		stackPanel2.Children.Add(patreonButton);
		stackPanel2.Children.Add(aboutButton);
		stackPanel2.Children.Add(unlockButton);
		Grid.SetColumn(stackPanel2, 1);
		grid.Children.Add(stackPanel2);
		PrepareEntrance(grid, 20, 10.0);
		return grid;
	}

	private Control BuildNews()
	{
		StackPanel stackPanel = new StackPanel
		{
			Spacing = 6.0
		};
		newsTitle.FontSize = 11.0;
		newsTitle.FontWeight = FontWeight.DemiBold;
		newsTitle.LetterSpacing = 1.7;
		newsTitle.Foreground = AccentHotBrush;
		stackPanel.Children.Add(newsTitle);
		newsList.Spacing = 5.0;
		stackPanel.Children.Add(newsList);
		Border border = new Border
		{
			Width = 310.0,
			HorizontalAlignment = HorizontalAlignment.Right,
			VerticalAlignment = VerticalAlignment.Bottom,
			Background = new SolidColorBrush(Color.FromArgb(176, 21, 10, 14)),
			BorderBrush = new SolidColorBrush(App.PanelBorder),
			BorderThickness = new Thickness(0.65),
			CornerRadius = new CornerRadius(12.0),
			Padding = new Thickness(16.0, 12.0, 16.0, 13.0),
			Child = stackPanel
		};
		SetNews("PC PORT  ·  " + VersionText, new _003C_003Ez__ReadOnlySingleElementList<string>(LauncherEnvironment.IsNative ? "For Windows and Linux. Based on the port by Keep Tryin." : "Created by Keep Tryin, for the community."));
		PrepareEntrance(border, 90, 15.0);
		return border;
	}

	private void SetNews(string title, IEnumerable<string> lines)
	{
		newsTitle.Text = title;
		newsList.Children.Clear();
		bool flag = title.StartsWith("WHAT'S NEW", StringComparison.Ordinal);
		foreach (string item in lines.Take(6))
		{
			TextBlock textBlock = new TextBlock
			{
				Text = item,
				FontSize = 13.0,
				Opacity = 0.86,
				TextWrapping = TextWrapping.Wrap
			};
			if (!flag)
			{
				newsList.Children.Add(textBlock);
				continue;
			}
			Grid grid = new Grid();
			grid.ColumnDefinitions.Add(new ColumnDefinition(new GridLength(14.0)));
			grid.ColumnDefinitions.Add(new ColumnDefinition(GridLength.Star));
			grid.Children.Add(new TextBlock
			{
				Text = "•",
				FontSize = 13.0,
				Foreground = AccentHotBrush
			});
			Grid.SetColumn(textBlock, 1);
			grid.Children.Add(textBlock);
			newsList.Children.Add(grid);
		}
	}

	private Control BuildBottomBar()
	{
		Grid grid = new Grid();
		grid.ColumnDefinitions.Add(new ColumnDefinition(GridLength.Star));
		grid.ColumnDefinitions.Add(new ColumnDefinition(GridLength.Auto));
		StackPanel stackPanel = new StackPanel
		{
			Spacing = 8.0,
			VerticalAlignment = VerticalAlignment.Bottom,
			Margin = new Thickness(0.0, 0.0, 24.0, 0.0)
		};
		StackPanel stackPanel2 = new StackPanel
		{
			Orientation = Orientation.Horizontal,
			Spacing = 10.0
		};
		updateText.FontSize = 14.0;
		updateText.FontWeight = FontWeight.DemiBold;
		updateText.VerticalAlignment = VerticalAlignment.Center;
		stackPanel2.Children.Add(updateText);
		updateButton = GhostButton("Update", Icons.Download, (object? _, RoutedEventArgs _) =>
		{
			UpdateClicked();
		});
		chooseFileButton = new Button
		{
			Content = "Choose file",
			FontSize = 12.0,
			Background = Brushes.Transparent,
			BorderThickness = new Thickness(0.0),
			Opacity = 0.72,
			VerticalAlignment = VerticalAlignment.Center
		};
		chooseFileButton.Click += (object? _, RoutedEventArgs _) =>
		{
			ChooseFileClicked();
		};
		stackPanel2.Children.Add(updateButton);
		stackPanel2.Children.Add(chooseFileButton);
		updateRow.Child = stackPanel2;
		updateRow.IsVisible = false;
		stackPanel.Children.Add(updateRow);
		stackPanel.Children.Add(BuildInstallRow());
		updateProgress.Height = 5.0;
		updateProgress.Minimum = 0.0;
		updateProgress.Maximum = 1.0;
		updateProgress.CornerRadius = new CornerRadius(3.0);
		updateProgress.Foreground = AccentBrush;
		updateProgress.Background = new SolidColorBrush(Color.FromArgb(50, byte.MaxValue, byte.MaxValue, byte.MaxValue));
		updateProgress.IsVisible = false;
		stackPanel.Children.Add(updateProgress);
		statusText.FontSize = 12.0;
		statusText.Opacity = 0.72;
		statusText.TextWrapping = TextWrapping.Wrap;
		stackPanel.Children.Add(statusText);
		grid.Children.Add(stackPanel);
		StackPanel stackPanel3 = new StackPanel
		{
			Spacing = 7.0,
			VerticalAlignment = VerticalAlignment.Bottom
		};
		playButton = new Button
		{
			Width = 310.0,
			Height = 68.0,
			CornerRadius = new CornerRadius(12.0),
			BorderThickness = new Thickness(0.0),
			Foreground = Brushes.White,
			FontSize = 22.0,
			FontWeight = FontWeight.DemiBold,
			HorizontalContentAlignment = HorizontalAlignment.Center,
			VerticalContentAlignment = VerticalAlignment.Center,
			Background = new LinearGradientBrush
			{
				StartPoint = new RelativePoint(0.0, 0.5, RelativeUnit.Relative),
				EndPoint = new RelativePoint(1.0, 0.5, RelativeUnit.Relative),
				GradientStops = 
				{
					new GradientStop(Color.FromArgb(byte.MaxValue, 187, 40, 32), 0.0),
					new GradientStop(Color.FromArgb(byte.MaxValue, 244, 77, 42), 0.55),
					new GradientStop(Color.FromArgb(byte.MaxValue, byte.MaxValue, 126, 61), 1.0)
				}
			},
			Content = ButtonContent(Icons.Play, "PLAY", 26.0, 3.6, filled: true)
		};
		playButton.Resources["ButtonBackgroundPointerOver"] = playButton.Background;
		playButton.Resources["ButtonBackgroundPressed"] = playButton.Background;
		playButton.Click += (object? _, RoutedEventArgs _) =>
		{
			Play();
		};
		AttachSmoothHover(playButton, 1.025);
		stackPanel3.Children.Add(playButton);
		controllerHint.Text = "A  Select    B  Back    ☰  Play";
		controllerHint.FontSize = 11.0;
		controllerHint.Opacity = 0.5;
		controllerHint.TextAlignment = TextAlignment.Right;
		controllerHint.IsVisible = false;
		stackPanel3.Children.Add(controllerHint);
		Grid.SetColumn(stackPanel3, 1);
		grid.Children.Add(stackPanel3);
		PrepareEntrance(grid, 165, 12.0);
		return grid;
	}

	private Control BuildSettingsCard()
	{
		Grid grid = new Grid();
		for (int i = 0; i < 7; i++)
		{
			grid.RowDefinitions.Add(new RowDefinition(GridLength.Auto));
		}
		AddSettingRow(grid, 0, Icons.Display, "Display", "Choose which monitor hosts the game.", displayCombo);
		AddSettingRow(grid, 1, Icons.Mode, "Display mode", "Windowed, borderless or exclusive fullscreen.", modeCombo);
		AddSettingRow(grid, 2, Icons.Resize, "Window resolution", "Controls the presentation surface.", windowResolutionCombo);
		AddSettingRow(grid, 3, Icons.Grid, "Internal resolution", "Controls the actual 3D rendering resolution.", internalResolutionCombo);
		AddSettingRow(grid, 4, Icons.Antialias, "Anti-aliasing", "Smooths jagged 3D edges. Higher costs more GPU time.", msaaCombo);
		AddSettingRow(grid, 5, Icons.Sync, "VSync", "Synchronize presentation with the selected display.", vsyncToggle);
		AddSettingRow(grid, 6, Icons.Log, "Diagnostic log", LauncherEnvironment.IsNative ? "Writes to the folder logs, for bug reports. It names folders on your computer." : "Writes Logs\\Raging Blast 2.log for bug reports. No personal data.", logToggle, separator: false);
		Grid grid2 = new Grid
		{
			Margin = new Thickness(4.0, 0.0, 0.0, 6.0)
		};
		grid2.ColumnDefinitions.Add(new ColumnDefinition(GridLength.Star));
		grid2.ColumnDefinitions.Add(new ColumnDefinition(GridLength.Auto));
		StackPanel stackPanel = new StackPanel
		{
			Spacing = 3.0,
			VerticalAlignment = VerticalAlignment.Center
		};
		stackPanel.Children.Add(BuildCardTabs());
		cardSubtitle = new TextBlock
		{
			Text = "Display, rendering resolution, anti-aliasing and synchronization.",
			Opacity = 0.58,
			FontSize = 12.0,
			TextWrapping = TextWrapping.Wrap
		};
		stackPanel.Children.Add(cardSubtitle);
		grid2.Children.Add(stackPanel);
		Control item = BuildInputBody();
		stackPanel.Children.Add(inputTopBar);
		graphicsActions = new StackPanel
		{
			Orientation = Orientation.Horizontal,
			Spacing = 8.0,
			VerticalAlignment = VerticalAlignment.Center
		};
		resetButton = GhostButton("Reset", Icons.Reset, (object? _, RoutedEventArgs _) =>
		{
			ResetToRecommended();
		});
		saveButton = GhostButton("Save", Icons.Save, (object? _, RoutedEventArgs _) =>
		{
			SaveSettings("Settings saved");
		});
		graphicsActions.Children.Add(resetButton);
		graphicsActions.Children.Add(saveButton);
		Grid.SetColumn(graphicsActions, 1);
		grid2.Children.Add(graphicsActions);
		inputActions = new StackPanel
		{
			Orientation = Orientation.Horizontal,
			Spacing = 8.0,
			VerticalAlignment = VerticalAlignment.Center,
			IsVisible = false
		};
		inputResetButton = GhostButton("Reset", Icons.Reset, (object? _, RoutedEventArgs _) =>
		{
			ResetInput();
		});
		inputActions.Children.Add(inputResetButton);
		Grid.SetColumn(inputActions, 1);
		grid2.Children.Add(inputActions);
		graphicsBody = grid;
		Panel panel = new Panel();
		panel.Children.Add(grid);
		panel.Children.Add(item);
		BuildExtrasBody();
		extrasPage.Content = extrasBody;
		panel.Children.Add(extrasPage);
		StackPanel stackPanel2 = new StackPanel();
		stackPanel2.Children.Add(grid2);
		stackPanel2.Children.Add(panel);
		Border border = new Border
		{
			Width = 730.0,
			HorizontalAlignment = HorizontalAlignment.Left,
			VerticalAlignment = VerticalAlignment.Center,
			Background = new SolidColorBrush(App.Panel),
			BorderBrush = new SolidColorBrush(App.PanelBorder),
			BorderThickness = new Thickness(0.65),
			CornerRadius = new CornerRadius(15.0),
			Padding = new Thickness(18.0, 11.0, 18.0, 5.0),
			Child = stackPanel2
		};
		PrepareEntrance(border, 60, 15.0);
		return border;
	}

	private static void AddSettingRow(Grid parent, int row, Geometry icon, string title, string subtitle, Control control, bool separator = true)
	{
		Grid grid = new Grid
		{
			Margin = new Thickness(6.0, 4.0, 3.0, 4.0)
		};
		grid.ColumnDefinitions.Add(new ColumnDefinition(new GridLength(38.0)));
		grid.ColumnDefinitions.Add(new ColumnDefinition(GridLength.Star));
		grid.ColumnDefinitions.Add(new ColumnDefinition(new GridLength(300.0)));
		grid.Children.Add(IconPath(icon, 20.0, AccentHotBrush));
		StackPanel stackPanel = new StackPanel
		{
			Spacing = 2.0,
			VerticalAlignment = VerticalAlignment.Center,
			Margin = new Thickness(12.0, 0.0)
		};
		stackPanel.Children.Add(new TextBlock
		{
			Text = title,
			FontSize = 15.0,
			FontWeight = FontWeight.DemiBold
		});
		stackPanel.Children.Add(new TextBlock
		{
			Text = subtitle,
			FontSize = 11.0,
			Opacity = 0.52,
			TextWrapping = TextWrapping.Wrap
		});
		Grid.SetColumn(stackPanel, 1);
		grid.Children.Add(stackPanel);
		control.HorizontalAlignment = HorizontalAlignment.Stretch;
		control.VerticalAlignment = VerticalAlignment.Center;
		control.MinHeight = 40.0;
		if (control is ComboBox comboBox)
		{
			comboBox.CornerRadius = new CornerRadius(10.0);
			comboBox.Padding = new Thickness(12.0, 6.0, 12.0, 6.0);
			comboBox.BorderThickness = new Thickness(0.65);
			comboBox.MaxDropDownHeight = 300.0;
		}
		Grid.SetColumn(control, 2);
		grid.Children.Add(control);
		Grid.SetRow(grid, row);
		parent.Children.Add(grid);
		if (separator)
		{
			Border border = new Border
			{
				Height = 1.0,
				Background = new SolidColorBrush(Color.FromArgb(22, byte.MaxValue, byte.MaxValue, byte.MaxValue)),
				Margin = new Thickness(60.0, 0.0, 0.0, 0.0),
				VerticalAlignment = VerticalAlignment.Bottom
			};
			Grid.SetRow(border, row);
			parent.Children.Add(border);
		}
	}

	private async Task CheckForUpdates()
	{
		UpdateService.CleanUpOldLauncher();
		if (LauncherEnvironment.IsNative)
		{
			if (!UpdateService.UpdatedByRecompLauncher)
			{
				await CheckNativeUpdate();
			}
			return;
		}
		if (LauncherEnvironment.IsSteamDeck)
		{
			return;
		}
		try
		{
			UpdateManifest found = await UpdateService.FetchAsync();
			if ((object)found == null)
			{
				return;
			}
			manifest = found;
			if (found.Notes.Count > 0)
			{
				SetNews("WHAT'S NEW", found.Notes);
			}
			bool launcherOld = UpdateService.LauncherIsOld(found);
			bool gameOld = await UpdateService.GameIsOld(found);
			if (Program.JustUpdated & gameOld)
			{
				GameUpdate game = found.Game;
				if ((object)game != null && !game.NeedsFullDownload)
				{
					if (await AutoUpdateGame(game))
					{
						gameOld = false;
					}
					else
					{
						gameNeedsBrowser = true;
					}
				}
			}
			ShowUpdate(launcherOld, gameOld);
			if (Program.JustUpdated && !launcherOld && !gameOld && ContentOutdated())
			{
				await UpdateContent();
			}
			if (!Program.JustUpdated && Environment.GetEnvironmentVariable("RB2_UPDATE_TEST_CLICK") == "1")
			{
				await UpdateClicked();
			}
		}
		catch (Exception)
		{
		}
	}

	// ponytail: it only opens the release's page. Unpacking the new version over this one can come when players ask for it.
	private async Task CheckNativeUpdate()
	{
		nativeRelease = await UpdateService.FindNativeUpdateAsync();
		updateKind = nativeRelease != null ? UpdateKind.Page : UpdateKind.None;
		updateRow.IsVisible = nativeRelease != null;
		chooseFileButton.IsVisible = false;
		if (nativeRelease != null)
		{
			updateText.Text = $"Version {nativeRelease.Version} is available";
			updateButton.Content = ButtonContent(Icons.Download, "Download", 16.0, 0.8);
		}
	}

	private async Task CheckUpdatesClicked()
	{
		if (updating)
		{
			return;
		}
		checkUpdatesButton.IsEnabled = false;
		SetStatus("Checking for updates…", Brushes.White);
		try
		{
			if (LauncherEnvironment.IsNative)
			{
				await CheckNativeUpdate();
				SetStatus(UpdateService.LastCheckError is string failed ? "Could not check for updates (" + failed + "). Try again in a moment." : nativeRelease != null ? "An update is available" : "You are up to date",
					UpdateService.LastCheckError != null ? WarningBrush : SuccessBrush);
				return;
			}
			UpdateManifest updateManifest = await UpdateService.FetchAsync();
			if ((object)updateManifest == null)
			{
				MainWindow mainWindow = this;
				string lastCheckError = UpdateService.LastCheckError;
				mainWindow.SetStatus((lastCheckError != null) ? ("Could not check for updates (" + lastCheckError + "). Try again in a moment.") : "Could not check for updates. Check your connection and try again.", WarningBrush);
				return;
			}
			manifest = updateManifest;
			if (updateManifest.Notes.Count > 0)
			{
				SetNews("WHAT'S NEW", updateManifest.Notes);
			}
			bool launcherOld = UpdateService.LauncherIsOld(updateManifest);
			bool flag = await UpdateService.GameIsOld(updateManifest);
			ShowUpdate(launcherOld, flag);
			SetStatus((launcherOld | flag) ? "An update is available" : "You are up to date", SuccessBrush);
		}
		catch (Exception ex)
		{
			SetStatus("Could not check for updates (" + ex.Message.Trim().TrimEnd('.') + ").", WarningBrush);
		}
		finally
		{
			checkUpdatesButton.IsEnabled = true;
		}
	}

	private void BeginAutoUpdate(string text)
	{
		updating = true;
		updateText.Text = text;
		Button button = updateButton;
		bool isVisible = (chooseFileButton.IsVisible = false);
		button.IsVisible = isVisible;
		updateProgress.Value = 0.0;
		updateProgress.IsVisible = true;
		updateRow.IsVisible = true;
		playButton.IsEnabled = false;
	}

	private void EndAutoUpdate()
	{
		updating = false;
		updateProgress.IsVisible = false;
		updateRow.IsVisible = false;
		updateButton.IsVisible = true;
		playButton.IsEnabled = true;
	}

	private async Task<bool> AutoUpdateLauncher(UpdateManifest found)
	{
		BeginAutoUpdate("Updating the launcher to " + found.Launcher.Version.ToString(3) + "…");
		try
		{
			await UpdateService.InstallLauncherAsync(found, new Progress<double>((double share) =>
			{
				updateProgress.Value = share;
			}));
			launching = true;
			Close();
			return true;
		}
		catch (Exception ex) when ((ex is HttpRequestException || ex is TaskCanceledException || ex is IOException || ex is InvalidDataException || ex is UnauthorizedAccessException || ex is InvalidOperationException || ex is CryptographicException) ? true : false)
		{
			EndAutoUpdate();
			UpdateService.LogUpdateError("launcher update to " + found.Launcher.Version.ToString(3), "launcher", ex);
			SetStatus("The launcher could not update by itself", WarningBrush);
			return false;
		}
	}

	private async Task<bool> AutoUpdateGame(GameUpdate game)
	{
		BeginAutoUpdate("Updating the game to " + game.Version + "…");
		string package = null;
		string step = "download";
		try
		{
			package = await UpdateService.DownloadPackageAsync(game, new Progress<double>((double share) =>
			{
				updateProgress.Value = share;
			}));
			step = "install";
			await UpdateService.ApplyGamePackageAsync(package, game);
			EndAutoUpdate();
			SetStatus("Game updated to " + game.Version, SuccessBrush);
			return true;
		}
		catch (Exception ex) when ((ex is HttpRequestException || ex is TaskCanceledException || ex is IOException || ex is InvalidDataException || ex is UnauthorizedAccessException || ex is InvalidOperationException || ex is CryptographicException) ? true : false)
		{
			EndAutoUpdate();
			string text = UpdateService.ExplainUpdateError(ex, step);
			UpdateService.LogUpdateError("game update to " + game.Version, step, ex);
			SetStatus("The game could not update by itself", WarningBrush);
			await ShowMessage("The game could not update by itself", text + Environment.NewLine + Environment.NewLine + "You can also press Download, then Choose file with the downloaded zip.");
			return false;
		}
		finally
		{
			try
			{
				if (package != null && File.Exists(package))
				{
					File.Delete(package);
				}
			}
			catch (Exception ex2) when ((ex2 is IOException || ex2 is UnauthorizedAccessException) ? true : false)
			{
			}
		}
	}

	public void ShowUpdateForPreview()
	{
		SetNews("WHAT'S NEW", new _003C_003Ez__ReadOnlyArray<string>(new string[3] { "Fixed the Character Select stage in the release", "Fixed the Dragon Fist crash on repeated use", "New Check for Updates button" }));
		updateKind = UpdateKind.Game;
		updateText.Text = "Game update 0.9.1 is available";
		updateRow.IsVisible = true;
		updateButton.Content = ButtonContent(Icons.Download, "Download", 16.0, 0.8);
	}

	private void WatchForPackage(GameUpdate game)
	{
		readyPackage = null;
		updateButton.Content = ButtonContent(Icons.Download, "Download", 16.0, 0.8);
		packageWatch?.Stop();
		packageWatch = new DispatcherTimer(TimeSpan.FromSeconds(2L), DispatcherPriority.Background, async (object? _, EventArgs _) =>
		{
			if (packageSearching || readyPackage != null)
			{
				return;
			}
			packageSearching = true;
			try
			{
				string text = await UpdateService.FindDownloadedAsync(game);
				if (text != null)
				{
					MarkPackageReady(text);
				}
			}
			finally
			{
				packageSearching = false;
			}
		});
		packageWatch.Start();
	}

	private void MarkPackageReady(string package)
	{
		readyPackage = package;
		updateButton.Content = ButtonContent(Icons.Save, "Install Update", 16.0, 0.8);
		SetStatus("Update downloaded and checked. Close the game before installing.", SuccessBrush);
	}

	private void ShowUpdate(bool launcherOld, bool gameOld)
	{
		if ((object)manifest == null)
		{
			return;
		}
		TextBlock textBlock;
		string text;
		if (launcherOld)
		{
			updateKind = UpdateKind.Launcher;
			textBlock = updateText;
			if (gameOld)
			{
				GameUpdate game = manifest.Game;
				if ((object)game != null)
				{
					text = $"Launcher {manifest.Launcher.Version.ToString(3)} and game {game.Version} are available";
					goto IL_00b4;
				}
			}
			text = "Launcher " + manifest.Launcher.Version.ToString(3) + " is available";
			goto IL_00b4;
		}
		if (gameOld)
		{
			GameUpdate game2 = manifest.Game;
			if ((object)game2 != null && game2.NeedsFullDownload)
			{
				updateKind = UpdateKind.Game;
				updateText.Text = "Game " + game2.Version + " needs the full download";
				updateRow.IsVisible = true;
				chooseFileButton.IsVisible = false;
				packageWatch?.Stop();
				updateButton.Content = ButtonContent(Icons.Download, "Download", 16.0, 0.8);
				return;
			}
		}
		if (gameOld)
		{
			GameUpdate game3 = manifest.Game;
			if ((object)game3 != null)
			{
				updateKind = UpdateKind.Game;
				updateText.Text = "Game update " + game3.Version + " is available";
				updateRow.IsVisible = true;
				chooseFileButton.IsVisible = gameNeedsBrowser;
				if (gameNeedsBrowser)
				{
					WatchForPackage(game3);
				}
				else
				{
					updateButton.Content = ButtonContent(Icons.Download, "Update", 16.0, 0.8);
				}
				return;
			}
		}
		if (ContentOutdated())
		{
			updateKind = UpdateKind.Content;
			updateText.Text = (ContentService.IsReady() ? ("Game content " + manifest.Content.Version + " is available") : "The game's content is not downloaded yet");
			updateRow.IsVisible = true;
			chooseFileButton.IsVisible = false;
			packageWatch?.Stop();
			updateButton.Content = ButtonContent(Icons.Download, "Download", 16.0, 0.8);
		}
		else
		{
			updateKind = UpdateKind.None;
			updateRow.IsVisible = false;
			packageWatch?.Stop();
		}
		return;
		IL_00b4:
		textBlock.Text = text;
		updateButton.Content = ButtonContent(Icons.Download, "Update", 16.0, 0.8);
		chooseFileButton.IsVisible = false;
		updateRow.IsVisible = true;
	}

	private bool ContentOutdated()
	{
		ContentInfo contentInfo = manifest?.Content;
		if ((object)contentInfo != null && GameInstaller.IsInstalled())
		{
			return ContentService.Outdated(contentInfo).Count > 0;
		}
		return false;
	}

	private async Task<bool> UpdateContent()
	{
		ContentInfo content = manifest?.Content;
		if ((object)content == null)
		{
			return false;
		}
		BeginAutoUpdate("Updating the game's content…");
		try
		{
			ContentService.Result result = await ContentService.InstallAsync(content, new Progress<ContentService.Progress>((ContentService.Progress p) =>
			{
				updateProgress.Value = p.Share;
				SetStatus($"{p.Stage}  {p.Share * 100.0:F0}%", Brushes.White);
			}));
			EndAutoUpdate();
			SetStatus((result.BytesDownloaded > 0) ? "Game content ready. Press PLAY." : "Game content checked: up to date", SuccessBrush);
			return true;
		}
		catch (Exception ex) when ((ex is HttpRequestException || ex is TaskCanceledException || ex is IOException || ex is InvalidDataException || ex is UnauthorizedAccessException || ex is InvalidOperationException) ? true : false)
		{
			EndAutoUpdate();
			UpdateService.LogUpdateError("content " + content.Version, "content", ex);
			SetStatus("The game's content was not updated", WarningBrush);
			await ShowMessage("The game's content could not be downloaded", UpdateService.ExplainUpdateError(ex, "download") + Environment.NewLine + Environment.NewLine + "Press Download to try again: what was already downloaded is kept.");
			return false;
		}
		finally
		{
			ShowUpdate(launcherOld: false, gameOld: false);
		}
	}

	private async Task UpdateClicked()
	{
		if (updateKind == UpdateKind.Page && nativeRelease != null)
		{
			OpenLink(nativeRelease.Page);
			SetStatus("Unpack the new version over this folder. Your saves, settings and mods stay.", Brushes.White);
			return;
		}
		if ((object)manifest == null || updating)
		{
			return;
		}
		if (updateKind == UpdateKind.Launcher)
		{
			if (!(await AutoUpdateLauncher(manifest)))
			{
				ShowUpdate(launcherOld: true, await UpdateService.GameIsOld(manifest));
			}
		}
		else if (updateKind == UpdateKind.Content)
		{
			await UpdateContent();
		}
		else
		{
			if (updateKind != UpdateKind.Game)
			{
				return;
			}
			GameUpdate game = manifest.Game;
			if ((object)game == null)
			{
				return;
			}
			if (game.NeedsFullDownload)
			{
				OpenLink(game.DownloadUrl);
				SetStatus("Install the full game in a new folder. Your progress is in assets\\DB_SAVE and SaveData: copy them over.", Brushes.White);
				return;
			}
			string text = readyPackage;
			if (text != null)
			{
				await Install(text, game);
			}
			else if (gameNeedsBrowser)
			{
				OpenLink(game.DownloadUrl);
				SetStatus("Keep the file in Downloads. When it finishes, this button becomes Install Update.", Brushes.White);
			}
			else if (await AutoUpdateGame(game))
			{
				ShowUpdate(launcherOld: false, gameOld: false);
				if (ContentOutdated())
				{
					await UpdateContent();
				}
			}
			else
			{
				gameNeedsBrowser = true;
				ShowUpdate(launcherOld: false, gameOld: true);
			}
		}
	}

	private async Task ChooseFileClicked()
	{
		GameUpdate game = manifest?.Game;
		if ((object)game != null && !game.NeedsFullDownload)
		{
			string text = (await StorageProvider.OpenFilePickerAsync(new FilePickerOpenOptions
			{
				Title = "Choose the update package",
				AllowMultiple = false,
				FileTypeFilter = new _003C_003Ez__ReadOnlySingleElementList<FilePickerFileType>(new FilePickerFileType("Update package")
				{
					Patterns = new _003C_003Ez__ReadOnlySingleElementList<string>("*.zip")
				})
			})).FirstOrDefault()?.TryGetLocalPath();
			if (text != null)
			{
				await Install(text, game);
			}
		}
	}

	private async Task Install(string package, GameUpdate game)
	{
		Button button = chooseFileButton;
		bool isEnabled = (updateButton.IsEnabled = false);
		button.IsEnabled = isEnabled;
		try
		{
			SetStatus("Installing the update…", Brushes.White);
			await UpdateService.ApplyGamePackageAsync(package, game);
			SetStatus("Game updated to " + game.Version, SuccessBrush);
			ShowUpdate(launcherOld: false, gameOld: false);
		}
		catch (Exception ex) when ((ex is IOException || ex is InvalidDataException || ex is UnauthorizedAccessException || ex is InvalidOperationException) ? true : false)
		{
			SetStatus("The update was not installed", WarningBrush);
			UpdateService.LogUpdateError("game update to " + game.Version + " from a chosen file", "install", ex);
			await ShowMessage("Update failed", UpdateService.ExplainUpdateError(ex, "install"));
		}
		finally
		{
			Button button2 = chooseFileButton;
			isEnabled = (updateButton.IsEnabled = true);
			button2.IsEnabled = isEnabled;
		}
	}

	private void OpenLink(string address)
	{
		try
		{
			Process.Start(new ProcessStartInfo(address)
			{
				UseShellExecute = true
			});
		}
		catch (Exception ex) when ((ex is InvalidOperationException || ex is Win32Exception) ? true : false)
		{
			SetStatus(address, Brushes.White);
		}
	}

	private static Button IconButton(Geometry icon, string tip, bool filled, EventHandler<RoutedEventArgs> click)
	{
		Button button = new Button
		{
			Content = IconPath(icon, 18.0, Brushes.White, filled),
			Width = 44.0,
			Height = 44.0,
			Padding = new Thickness(0.0),
			Background = new SolidColorBrush(Color.FromArgb(155, 18, 12, 16)),
			BorderBrush = new SolidColorBrush(Color.FromArgb(34, byte.MaxValue, byte.MaxValue, byte.MaxValue)),
			BorderThickness = new Thickness(0.65),
			CornerRadius = new CornerRadius(10.0),
			HorizontalContentAlignment = HorizontalAlignment.Center,
			VerticalContentAlignment = VerticalAlignment.Center
		};
		ToolTip.SetTip(button, tip);
		button.Click += click;
		AttachSmoothHover(button, 1.06);
		return button;
	}

	private void LoadDisplays()
	{
		try
		{
			List<Screen> list = Screens.All.OrderByDescending((Screen screen2) => screen2.IsPrimary).ToList();
			for (int num = 0; num < list.Count; num++)
			{
				Screen screen = list[num];
				string value = (screen.IsPrimary ? "Primary" : $"Display {num + 1}");
				displays.Add(new DisplayOption(num, $"{value}  ·  {screen.Bounds.Width} × {screen.Bounds.Height}", (uint)screen.Bounds.Width, (uint)screen.Bounds.Height, (uint)screen.WorkingArea.Width, (uint)screen.WorkingArea.Height));
			}
		}
		catch
		{
		}
		if (displays.Count == 0)
		{
			uint num2;
			uint num3;
			if (!LauncherEnvironment.IsSteamDeck)
			{
				num2 = 1920u;
				num3 = 1080u;
			}
			else
			{
				num2 = 1280u;
				num3 = 800u;
			}
			displays.Add(new DisplayOption(0, $"Primary display  ·  {num2} × {num3}", num2, num3, num2, num3));
		}
	}

	private LauncherSettings RecommendedSettings(bool diagnosticLog)
	{
		DisplayOption displayOption = displays[Math.Clamp(settings.DisplayIndex, 0, displays.Count - 1)];
		bool flag = !LauncherEnvironment.IsSteamDeck && displayOption.Height >= 1080;
		return new LauncherSettings
		{
			DisplayIndex = displayOption.Index,
			DisplayMode = LauncherDisplayMode.Borderless,
			WindowWidth = displayOption.Width,
			WindowHeight = displayOption.Height,
			InternalWidth = (flag ? 1920u : 1280u),
			InternalHeight = (flag ? 1080u : 720u),
			VSync = true,
			DiagnosticLog = diagnosticLog
		};
	}

	private void PopulateControls()
	{
		populating = true;
		if (displayCombo.ItemsSource == null)
		{
			displayCombo.ItemsSource = displays;
			displayCombo.SelectionChanged += (object? _, SelectionChangedEventArgs _) =>
			{
				if (!populating)
				{
					RebuildWindowResolutions();
				}
			};
			modeCombo.ItemsSource = Enum.GetValues<LauncherDisplayMode>();
			modeCombo.SelectionChanged += (object? _, SelectionChangedEventArgs _) =>
			{
				if (!populating)
				{
					RebuildWindowResolutions();
				}
			};
			internalResolutionCombo.ItemsSource = internalResolutions;
			msaaCombo.ItemsSource = msaaOptions;
			vsyncToggle.OnContent = "Enabled";
			vsyncToggle.OffContent = "Disabled";
			logToggle.OnContent = "Enabled";
			logToggle.OffContent = "Disabled";
		}
		displayCombo.SelectedIndex = Math.Clamp(settings.DisplayIndex, 0, displays.Count - 1);
		modeCombo.SelectedItem = settings.DisplayMode;
		internalResolutionCombo.SelectedItem = internalResolutions.FirstOrDefault((ResolutionOption option) => option.Width == settings.InternalWidth && option.Height == settings.InternalHeight) ?? internalResolutions.First((ResolutionOption option) => option.Height == 720u);
		msaaCombo.SelectedItem = msaaOptions.FirstOrDefault((MsaaOption option) => option.Samples == settings.Msaa) ?? msaaOptions[0];
		vsyncToggle.IsChecked = settings.VSync;
		logToggle.IsChecked = settings.DiagnosticLog;
		populating = false;
		RebuildWindowResolutions();
	}

	private void RebuildWindowResolutions()
	{
		DisplayOption displayOption = displays[Math.Max(0, displayCombo.SelectedIndex)];
		LauncherDisplayMode launcherDisplayMode = ((!(modeCombo.SelectedItem is LauncherDisplayMode launcherDisplayMode2)) ? LauncherDisplayMode.Borderless : launcherDisplayMode2);
		ResolutionOption resolutionOption = windowResolutionCombo.SelectedItem as ResolutionOption;
		(uint, uint) wanted = (((object)resolutionOption == null) ? (settings.WindowWidth, settings.WindowHeight) : (resolutionOption.Width, resolutionOption.Height));
		windowResolutions.Clear();
		if (launcherDisplayMode == LauncherDisplayMode.Borderless)
		{
			windowResolutions.Add(new ResolutionOption(displayOption.Width, displayOption.Height, $"{displayOption.Width} × {displayOption.Height}  ·  Display"));
		}
		else
		{
			uint num;
			uint num2;
			if (launcherDisplayMode != LauncherDisplayMode.Windowed)
			{
				uint width = displayOption.Width;
				uint height = displayOption.Height;
				num = height;
				num2 = width;
			}
			else
			{
				uint workWidth = displayOption.WorkWidth;
				uint height = displayOption.WorkHeight;
				num = height;
				num2 = workWidth;
			}
			List<(uint, uint)> list = new List<(uint, uint)>
			{
				(1280u, 720u),
				(1280u, 800u),
				(1366u, 768u),
				(1600u, 900u),
				(1920u, 1080u),
				(1920u, 1200u),
				(2560u, 1440u),
				(3840u, 2160u)
			};
			if (launcherDisplayMode == LauncherDisplayMode.Fullscreen)
			{
				list.Add((displayOption.Width, displayOption.Height));
			}
			foreach (var (num3, num4) in list.Distinct().OrderBy(((uint Width, uint Height) c) => c.Width * c.Height))
			{
				if (num3 <= num2 && num4 <= num)
				{
					bool flag = num3 == displayOption.Width && num4 == displayOption.Height;
					windowResolutions.Add(new ResolutionOption(num3, num4, flag ? $"{num3} × {num4}  ·  Display" : $"{num3} × {num4}"));
				}
			}
			if (windowResolutions.Count == 0)
			{
				windowResolutions.Add(new ResolutionOption(num2, num, $"{num2} × {num}"));
			}
		}
		windowResolutionCombo.ItemsSource = null;
		windowResolutionCombo.ItemsSource = windowResolutions.ToList();
		ComboBox comboBox = windowResolutionCombo;
		ResolutionOption resolutionOption2 = windowResolutions.FirstOrDefault((ResolutionOption option) => option.Width == wanted.Item1 && option.Height == wanted.Item2);
		if ((object)resolutionOption2 == null)
		{
			List<ResolutionOption> list2 = windowResolutions;
			resolutionOption2 = list2[list2.Count - 1];
		}
		comboBox.SelectedItem = resolutionOption2;
		windowResolutionCombo.IsEnabled = launcherDisplayMode != LauncherDisplayMode.Borderless;
	}

	private LauncherSettings PullSettings()
	{
		ResolutionOption resolutionOption = (windowResolutionCombo.SelectedItem as ResolutionOption) ?? windowResolutions[0];
		ResolutionOption resolutionOption2 = (internalResolutionCombo.SelectedItem as ResolutionOption) ?? internalResolutions.First((ResolutionOption option) => option.Height == 720u);
		return new LauncherSettings
		{
			DisplayIndex = Math.Max(0, displayCombo.SelectedIndex),
			DisplayMode = ((!(modeCombo.SelectedItem is LauncherDisplayMode launcherDisplayMode)) ? LauncherDisplayMode.Borderless : launcherDisplayMode),
			WindowWidth = resolutionOption.Width,
			WindowHeight = resolutionOption.Height,
			InternalWidth = resolutionOption2.Width,
			InternalHeight = resolutionOption2.Height,
			VSync = (vsyncToggle.IsChecked == true),
			Msaa = ((msaaCombo.SelectedItem as MsaaOption) ?? msaaOptions[0]).Samples,
			DiagnosticLog = (logToggle.IsChecked == true)
		};
	}

	private bool SaveSettings(string message)
	{
		try
		{
			settings = PullSettings();
			settingsService.Save(settings);
			if (LauncherEnvironment.IsNative)
			{
				NativeSettings.Save(LauncherEnvironment.InstallRoot, settings, input);
			}
			SetStatus(message, SuccessBrush);
			return true;
		}
		catch (Exception ex)
		{
			SetStatus("Could not save settings", WarningBrush);
			ShowMessage("Save failed", LauncherEnvironment.IsInstallWritable() ? ex.Message : "The game folder is read-only. Move the game to a folder you own (not Program Files) so settings, saves and mods can be written.");
			return false;
		}
	}

	private void ResetToRecommended()
	{
		settings = RecommendedSettings(logToggle.IsChecked == true);
		PopulateControls();
		SetStatus(LauncherEnvironment.IsSteamDeck ? "Steam Deck defaults restored" : "Recommended defaults restored", Brushes.White);
	}

	private void ReportEnvironment(bool firstRun)
	{
		if (!LauncherEnvironment.CpuSupported)
		{
			SetStatus("This processor has no SSE4.2 support; the game cannot run on it.", WarningBrush);
		}
		else if (!preview && !LauncherEnvironment.IsInstallWritable())
		{
			SetStatus("The game folder is read-only. Move it out of Program Files.", WarningBrush);
		}
		else if (firstRun && LauncherEnvironment.IsSteamDeck)
		{
			SetStatus("Steam Deck detected · recommended settings applied", Brushes.White);
		}
		else if (firstRun)
		{
			SetStatus("Recommended settings for this display", Brushes.White);
		}
		else
		{
			SetStatus(LauncherEnvironment.IsWine ? ("Settings loaded · " + LauncherEnvironment.PlatformLabel) : "Settings loaded", Brushes.White);
		}
	}

	private void SetStatus(string text, IBrush brush)
	{
		statusText.Text = text;
		statusText.Foreground = brush;
	}

	private async Task Play()
	{
		if (launching || updating)
		{
			return;
		}
		if (!LauncherEnvironment.CpuSupported)
		{
			await ShowMessage("Unsupported processor", "Raging Blast 2 PC Port needs a processor with SSE4.2 support.");
			return;
		}
		if (GameInstaller.IsInstalled() && !ContentService.IsReady())
		{
			if ((object)manifest?.Content == null)
			{
				await ShowMessage("Download the game's content first", "The game's content (music and interface art) is downloaded by the launcher. Connect to the internet and open the launcher again.");
			}
			else
			{
				await UpdateContent();
			}
			if (!ContentService.IsReady())
			{
				return;
			}
		}
		if (LauncherEnvironment.IsNative && !GameInstaller.IsInstalled() && NativeGame.Source(LauncherEnvironment.InstallRoot) is string known)
		{
			await Install(known);  // the port was updated: the game's code is built again
			if (!GameInstaller.IsInstalled())
			{
				return;
			}
		}
		if (!GameInstaller.IsInstalled())
		{
			installRow.IsVisible = true;
			await ShowMessage("Install the game first", "The port does not include the original game's files. Select your " + GameInstaller.RequiredGame + " disc image (.iso) with Select ISO, or a folder with its files.");
		}
		else
		{
			if (!(await ChooseStartingSave()) || !SaveSettings("Launching game…"))
			{
				return;
			}
			string text = System.IO.Path.Combine(LauncherEnvironment.InstallRoot, "Raging Blast 2.exe");
			if (!LauncherEnvironment.IsNative && !File.Exists(text))
			{
				await ShowMessage("Game not found", "Place the launcher beside Raging Blast 2.exe, then try again.");
				return;
			}
			try
			{
				launching = true;
				Process process = Process.Start(LauncherEnvironment.IsNative ? NativeGame.Start(LauncherEnvironment.InstallRoot) : HostShell.WindowsProgram(text, LauncherEnvironment.InstallRoot));
				// Steam's game mode and other launchers take the end of this program for the end of the game.
				if (process != null && (LauncherEnvironment.IsWine || OperatingSystem.IsLinux()))
				{
					Hide();
					await process.WaitForExitAsync();
					HideHomeInLogs();
				}
				Close();
			}
			catch (Exception ex)
			{
				launching = false;
				Show();
				await ShowMessage("Unable to launch", ex.Message);
			}
		}
	}

	private static void HideHomeInLogs() => RB2ModCore.NativeGame.HideHome(LauncherEnvironment.InstallRoot, Environment.GetFolderPath(Environment.SpecialFolder.UserProfile));

	private async Task OpenModManager()
	{
		string text = System.IO.Path.Combine(LauncherEnvironment.InstallRoot, "Mod Manager", "Raging Blast 2 Mod Manager.exe");
		if (!File.Exists(text))
		{
			text = System.IO.Path.Combine(LauncherEnvironment.InstallRoot, "Raging Blast 2 Mod Manager.exe");
		}
		string native = System.IO.Path.Combine(AppContext.BaseDirectory, "Raging Blast 2 Mod Manager");
		if (!File.Exists(text) && !File.Exists(native))
		{
			await ShowMessage("Mod Manager not found", "The Mod Manager is not in the game folder. Update the game, then try again.");
			return;
		}
		try
		{
			ProcessStartInfo info = HostShell.WindowsProgram(text, LauncherEnvironment.InstallRoot);
			if (!OperatingSystem.IsWindows() && File.Exists(native))
			{
				info = new ProcessStartInfo(native, ["--game", LauncherEnvironment.InstallRoot]) { UseShellExecute = false };
			}
			Process.Start(info)?.Dispose();
		}
		catch (Exception ex)
		{
			await ShowMessage("Unable to open the Mod Manager", ex.Message);
		}
	}

	public void ShowExtrasForPreview()
	{
		ShowTab(2);
	}

	public void ShowAboutForPreview()
	{
		ShowAbout();
	}

	private Task ShowAbout()
	{
		StackPanel stackPanel = new StackPanel
		{
			Spacing = 14.0,
			Width = 520.0,
			HorizontalAlignment = HorizontalAlignment.Center
		};
		stackPanel.Children.Add(new TextBlock
		{
			Text = "Keep Tryin",
			FontSize = 28.0,
			FontWeight = FontWeight.DemiBold,
			HorizontalAlignment = HorizontalAlignment.Center
		});
		stackPanel.Children.Add(new TextBlock
		{
			Text = LauncherEnvironment.IsNative ? "Keep Tryin made the original Raging Blast 2 PC Port. This version is based on it, and is not made or supported by Keep Tryin: github.com/" + UpdateService.NativeRepository : "Raging Blast 2 PC Port created by Keep Tryin, for the community.",
			FontSize = 14.0,
			Opacity = 0.66,
			TextAlignment = TextAlignment.Center,
			TextWrapping = TextWrapping.Wrap
		});
		Grid grid = new Grid
		{
			Margin = new Thickness(0.0, 7.0, 0.0, 0.0)
		};
		grid.ColumnDefinitions.Add(new ColumnDefinition(GridLength.Star));
		grid.ColumnDefinitions.Add(new ColumnDefinition(new GridLength(10.0)));
		grid.ColumnDefinitions.Add(new ColumnDefinition(GridLength.Star));
		Button button = BrandCard("https://www.youtube.com/@KeepTryin", Icons.YouTube, "YouTube", "@KeepTryin");
		Button button2 = BrandCard("https://www.patreon.com/KeepTryin", Icons.Patreon, "Patreon", "KeepTryin");
		Grid.SetColumn(button2, 2);
		grid.Children.Add(button);
		grid.Children.Add(button2);
		Button button3 = BrandCard("https://discord.gg/vtRWZEJ7fV", Icons.Discord, "Discord", "Join the community");
		stackPanel.Children.Add(button3);
		stackPanel.Children.Add(grid);
		stackPanel.Children.Add(new TextBlock
		{
			Text = VersionText + "  ·  " + LauncherEnvironment.PlatformLabel,
			FontSize = 11.0,
			Opacity = 0.45,
			HorizontalAlignment = HorizontalAlignment.Center
		});
		return ShowDialog("About", stackPanel, button3, button, button2);
	}

	private Task ShowMessage(string title, string message)
	{
		return ShowDialog(title, new TextBlock
		{
			Text = message,
			TextWrapping = TextWrapping.Wrap,
			FontSize = 14.0,
			MaxWidth = 520.0
		});
	}

	private Task ShowDialog(string title, Control body, params Control[] targets)
	{
		dialogClosed?.TrySetResult();
		Button close = new Button
		{
			Content = "Close",
			HorizontalAlignment = HorizontalAlignment.Right,
			HorizontalContentAlignment = HorizontalAlignment.Center,
			Width = 270.0,
			Height = 34.0,
			CornerRadius = new CornerRadius(4.0),
			Background = new SolidColorBrush(Color.FromArgb(byte.MaxValue, 48, 19, 25)),
			BorderBrush = new SolidColorBrush(Color.FromArgb(120, 241, 84, 50)),
			BorderThickness = new Thickness(1.0)
		};
		close.Click += (object? _, RoutedEventArgs _) =>
		{
			CloseDialog();
		};
		Grid grid = new Grid();
		grid.RowDefinitions.Add(new RowDefinition(GridLength.Auto));
		grid.RowDefinitions.Add(new RowDefinition(GridLength.Auto));
		grid.RowDefinitions.Add(new RowDefinition(GridLength.Auto));
		grid.Children.Add(new TextBlock
		{
			Text = title,
			FontSize = 20.0,
			FontWeight = FontWeight.DemiBold,
			Margin = new Thickness(24.0, 20.0, 24.0, 8.0)
		});
		Border border = new Border
		{
			Padding = new Thickness(24.0, 4.0, 24.0, 22.0),
			Child = body
		};
		Grid.SetRow(border, 1);
		grid.Children.Add(border);
		Border border2 = new Border
		{
			Background = new SolidColorBrush(Color.FromArgb(byte.MaxValue, 34, 13, 19)),
			Padding = new Thickness(24.0, 20.0),
			CornerRadius = new CornerRadius(0.0, 0.0, 8.0, 8.0),
			Child = close
		};
		Grid.SetRow(border2, 2);
		grid.Children.Add(border2);
		Border child = new Border
		{
			MinWidth = 600.0,
			MaxWidth = 660.0,
			HorizontalAlignment = HorizontalAlignment.Center,
			VerticalAlignment = VerticalAlignment.Center,
			Background = new SolidColorBrush(Color.FromArgb(byte.MaxValue, 25, 9, 14)),
			BorderBrush = new SolidColorBrush(Color.FromArgb(70, 241, 84, 50)),
			BorderThickness = new Thickness(0.65),
			CornerRadius = new CornerRadius(8.0),
			Child = grid
		};
		overlayHost.Children.Clear();
		overlayHost.Children.Add(new Viewbox
		{
			Stretch = Stretch.Uniform,
			StretchDirection = StretchDirection.DownOnly,
			Child = child
		});
		overlayHost.IsVisible = true;
		int num = 1 + targets.Length;
		List<Control> list = new List<Control>(num);
		CollectionsMarshal.SetCount(list, num);
		Span<Control> span = CollectionsMarshal.AsSpan(list);
		int num2 = 0;
		ReadOnlySpan<Control> readOnlySpan = new ReadOnlySpan<Control>(targets);
		readOnlySpan.CopyTo(span.Slice(num2, readOnlySpan.Length));
		num2 += readOnlySpan.Length;
		span[num2] = close;
		dialogTargets = list;
		dialogClosed = new TaskCompletionSource();
		Dispatcher.UIThread.Post(() =>
		{
			close.Focus(NavigationMethod.Directional);
		});
		return dialogClosed.Task;
	}

	private void CloseDialog()
	{
		overlayHost.IsVisible = false;
		overlayHost.Children.Clear();
		dialogTargets = new List<Control>();
		dialogClosed?.TrySetResult();
		dialogClosed = null;
		playButton.Focus(NavigationMethod.Directional);
	}

	private void OnKeyDown(object? sender, KeyEventArgs args)
	{
		if (args.Key == Key.Escape && DialogOpen)
		{
			CloseDialog();
			args.Handled = true;
		}
	}

	private void PollGamepad()
	{
		IReadOnlyList<GamepadCommand> readOnlyList = gamepad.Poll();
		if (controllerHint.IsVisible != gamepad.Connected)
		{
			controllerHint.IsVisible = gamepad.Connected;
		}
		if ((!IsActive && !LauncherEnvironment.IsSteamDeck) || PollPadCapture())
		{
			return;
		}
		foreach (GamepadCommand item in readOnlyList)
		{
			HandleGamepad(item);
		}
	}

	private void HandleGamepad(GamepadCommand command)
	{
		if (launching)
		{
			return;
		}
		if (DialogOpen)
		{
			HandleDialogGamepad(command);
			return;
		}
		if (gamepadDropDown == null)
		{
			ComboBox comboBox = Array.Find(new ComboBox[5] { displayCombo, modeCombo, windowResolutionCombo, internalResolutionCombo, msaaCombo }, (ComboBox box) => box.IsDropDownOpen);
			if (comboBox != null)
			{
				gamepadDropDown = comboBox;
				gamepadDropDownOriginal = comboBox.SelectedIndex;
			}
		}
		else if (!gamepadDropDown.IsDropDownOpen)
		{
			gamepadDropDown = null;
		}
		ComboBox comboBox2 = gamepadDropDown;
		if (comboBox2 != null)
		{
			HandleDropDownGamepad(comboBox2, command);
			return;
		}
		Control control = FocusManager?.GetFocusedElement() as Control;
		var (num, num2) = Locate(control);
		switch (command)
		{
		case GamepadCommand.Start:
			Play();
			return;
		case GamepadCommand.Info:
			ShowAbout();
			return;
		case GamepadCommand.Back:
			return;
		case GamepadCommand.TabLeft:
		case GamepadCommand.TabRight:
			ShowTab(Math.Clamp(cardTab + ((command == GamepadCommand.TabRight) ? 1 : (-1)), 0, CardTabs.Length - 1));
			Focus(CardTabs[cardTab]);
			return;
		}
		if (num < 0)
		{
			Focus(playButton);
			return;
		}
		Control control2 = navigationRows[num][num2];
		int num4;
		int num3;
		int num5;
		int num7;
		switch (command)
		{
		case GamepadCommand.Down:
			num4 = 1;
			goto IL_017d;
		case GamepadCommand.Up:
			num4 = -1;
			goto IL_017d;
		case GamepadCommand.Right:
			num3 = 1;
			goto IL_01e5;
		case GamepadCommand.Left:
			num3 = -1;
			goto IL_01e5;
		case GamepadCommand.Accept:
			{
				if (!(control2 is ComboBox comboBox3))
				{
					if (!(control2 is ToggleSwitch toggleSwitch))
					{
						if (control2 is Button button)
						{
							button.RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
						}
					}
					else
					{
						toggleSwitch.IsChecked = toggleSwitch.IsChecked != true;
					}
				}
				else
				{
					gamepadDropDown = comboBox3;
					gamepadDropDownOriginal = comboBox3.SelectedIndex;
					comboBox3.IsDropDownOpen = true;
				}
				break;
			}
			IL_017d:
			num5 = num4;
			for (int num6 = num + num5; num6 >= 0 && num6 < navigationRows.Count; num6 += num5)
			{
				Control[] array = navigationRows[num6];
				Control control3 = array[Math.Min(num2, array.Length - 1)];
				if (control3.IsEffectivelyVisible && control3.IsEffectivelyEnabled)
				{
					Focus(control3);
					break;
				}
			}
			break;
			IL_01e5:
			num7 = num3;
			if (control2 is ComboBox comboBox4)
			{
				int num8 = Math.Clamp(comboBox4.SelectedIndex + num7, 0, comboBox4.ItemCount - 1);
				if (num8 != comboBox4.SelectedIndex)
				{
					comboBox4.SelectedIndex = num8;
				}
			}
			else if (control2 is ToggleSwitch toggleSwitch2)
			{
				toggleSwitch2.IsChecked = num7 > 0;
			}
			else
			{
				Control[] array2 = navigationRows[num];
				int num9 = Math.Clamp(num2 + num7, 0, array2.Length - 1);
				Focus(array2[num9]);
			}
			break;
		}
	}

	private void HandleDropDownGamepad(ComboBox combo, GamepadCommand command)
	{
		switch (command)
		{
		default:
			return;
		case GamepadCommand.Up:
		case GamepadCommand.Left:
			combo.SelectedIndex = Math.Max(0, combo.SelectedIndex - 1);
			return;
		case GamepadCommand.Down:
		case GamepadCommand.Right:
			combo.SelectedIndex = Math.Min(combo.ItemCount - 1, combo.SelectedIndex + 1);
			return;
		case GamepadCommand.Back:
			combo.SelectedIndex = gamepadDropDownOriginal;
			break;
		case GamepadCommand.Accept:
		case GamepadCommand.Start:
			break;
		}
		combo.IsDropDownOpen = false;
		gamepadDropDown = null;
		Focus(combo);
	}

	private void HandleDialogGamepad(GamepadCommand command)
	{
		Control control = FocusManager?.GetFocusedElement() as Control;
		int num = Math.Max(0, dialogTargets.IndexOf(control));
		switch (command)
		{
		case GamepadCommand.Back:
		case GamepadCommand.Info:
			CloseDialog();
			break;
		case GamepadCommand.Accept:
			if (control is Button button)
			{
				button.RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
			}
			else
			{
				CloseDialog();
			}
			break;
		case GamepadCommand.Up:
		case GamepadCommand.Left:
			if (dialogTargets.Count > 0)
			{
				Focus(dialogTargets[(num + dialogTargets.Count - 1) % dialogTargets.Count]);
			}
			break;
		case GamepadCommand.Down:
		case GamepadCommand.Right:
			if (dialogTargets.Count > 0)
			{
				Focus(dialogTargets[(num + 1) % dialogTargets.Count]);
			}
			break;
		case GamepadCommand.Start:
			break;
		}
	}

	private (int Row, int Column) Locate(Control? control)
	{
		for (int i = 0; i < navigationRows.Count; i++)
		{
			int num = Array.IndexOf(navigationRows[i], control);
			if (num >= 0)
			{
				return (Row: i, Column: num);
			}
		}
		return (Row: -1, Column: -1);
	}

	private static void Focus(Control control)
	{
		control.Focus(NavigationMethod.Directional);
	}

	private static Avalonia.Controls.Shapes.Path IconPath(Geometry geometry, double size, IBrush brush, bool filled = false)
	{
		return new Avalonia.Controls.Shapes.Path
		{
			Data = geometry,
			Width = size,
			Height = size,
			Stretch = Stretch.Uniform,
			Stroke = (filled ? null : brush),
			StrokeThickness = (filled ? 0.0 : 1.6),
			StrokeLineCap = PenLineCap.Round,
			StrokeJoin = PenLineJoin.Round,
			Fill = (filled ? brush : null),
			VerticalAlignment = VerticalAlignment.Center
		};
	}

	private static Button GhostButton(string text, Geometry icon, EventHandler<RoutedEventArgs> click)
	{
		Button button = new Button();
		button.Content = ButtonContent(icon, text, 16.0, 0.8);
		button.MinWidth = 116.0;
		button.Height = 42.0;
		button.Padding = new Thickness(14.0, 8.0, 14.0, 8.0);
		button.Background = new SolidColorBrush(Color.FromArgb(155, 18, 12, 16));
		button.BorderBrush = new SolidColorBrush(Color.FromArgb(34, byte.MaxValue, byte.MaxValue, byte.MaxValue));
		button.BorderThickness = new Thickness(0.65);
		button.CornerRadius = new CornerRadius(10.0);
		button.HorizontalContentAlignment = HorizontalAlignment.Center;
		button.VerticalContentAlignment = VerticalAlignment.Center;
		button.Click += click;
		AttachSmoothHover(button, 1.018);
		return button;
	}

	private static StackPanel ButtonContent(Geometry icon, string text, double size, double letterSpacing, bool filled = false)
	{
		return new StackPanel
		{
			Orientation = Orientation.Horizontal,
			Spacing = 10.0,
			VerticalAlignment = VerticalAlignment.Center,
			Children = 
			{
				(Control)IconPath(icon, size, Brushes.White, filled),
				(Control)new TextBlock
				{
					Text = text,
					LetterSpacing = letterSpacing,
					VerticalAlignment = VerticalAlignment.Center
				}
			}
		};
	}

	private Button BrandCard(string address, Geometry mark, string title, string subtitle)
	{
		StackPanel stackPanel = new StackPanel
		{
			Spacing = 1.0,
			VerticalAlignment = VerticalAlignment.Center
		};
		stackPanel.Children.Add(new TextBlock
		{
			Text = title,
			FontWeight = FontWeight.DemiBold
		});
		stackPanel.Children.Add(new TextBlock
		{
			Text = subtitle,
			Opacity = 0.58,
			FontSize = 12.0
		});
		StackPanel stackPanel2 = new StackPanel
		{
			Orientation = Orientation.Horizontal,
			Spacing = 10.0
		};
		stackPanel2.Children.Add(IconPath(mark, 24.0, Brushes.White, filled: true));
		stackPanel2.Children.Add(stackPanel);
		Button button = new Button();
		button.Content = stackPanel2;
		button.HorizontalAlignment = HorizontalAlignment.Stretch;
		button.HorizontalContentAlignment = HorizontalAlignment.Left;
		button.Padding = new Thickness(13.0, 10.0, 13.0, 10.0);
		button.Background = new SolidColorBrush(Color.FromArgb(byte.MaxValue, 20, 16, 21));
		button.BorderBrush = new SolidColorBrush(App.PanelBorder);
		button.BorderThickness = new Thickness(0.65);
		button.CornerRadius = new CornerRadius(10.0);
		button.Click += (object? _, RoutedEventArgs _) =>
		{
			OpenLink(address);
		};
		return button;
	}

	private void PrepareEntrance(Control element, int delayMilliseconds, double offsetY)
	{
		if (preview)
		{
			return;
		}
		element.Opacity = 0.0;
		element.RenderTransform = TransformOperations.Parse($"translateY({offsetY}px)");
		element.Transitions = new Transitions
		{
			new DoubleTransition
			{
				Property = Visual.OpacityProperty,
				Duration = TimeSpan.FromMilliseconds(460L, 0L),
				Easing = new CubicEaseOut()
			},
			new TransformOperationsTransition
			{
				Property = Visual.RenderTransformProperty,
				Duration = TimeSpan.FromMilliseconds(560L, 0L),
				Easing = new CubicEaseOut()
			}
		};
		element.Loaded += (object? _, RoutedEventArgs _) =>
		{
			DispatcherTimer.RunOnce(() =>
			{
				element.Opacity = 1.0;
				element.RenderTransform = TransformOperations.Parse("translateY(0px)");
			}, TimeSpan.FromMilliseconds(Math.Max(1, delayMilliseconds), 0L));
		};
	}

	private static Canvas BuildStarField()
	{
		Canvas canvas = new Canvas
		{
			IsHitTestVisible = false,
			Opacity = 0.72
		};
		Random random = new Random(2048);
		for (int i = 0; i < 46; i++)
		{
			double num;
			if (i % 11 != 0)
			{
				num = ((i % 4 == 0) ? 1.25 : 0.8);
			}
			else
			{
				num = 1.8;
			}
			Ellipse ellipse = new Ellipse
			{
				Width = num,
				Height = num,
				Fill = new SolidColorBrush((i % 7 == 0) ? Color.FromArgb(150, byte.MaxValue, 184, 145) : Color.FromArgb(132, byte.MaxValue, 244, 239)),
				Opacity = 0.24 + random.NextDouble() * 0.34
			};
			Canvas.SetLeft(ellipse, 18.0 + random.NextDouble() * 1100.0);
			Canvas.SetTop(ellipse, 12.0 + random.NextDouble() * 650.0);
			canvas.Children.Add(ellipse);
		}
		return canvas;
	}

	private static void AttachSmoothHover(Control element, double hoverScale)
	{
		element.RenderTransformOrigin = RelativePoint.Center;
		element.RenderTransform = TransformOperations.Parse("scale(1)");
		element.Transitions = new Transitions
		{
			new TransformOperationsTransition
			{
				Property = Visual.RenderTransformProperty,
				Duration = TimeSpan.FromMilliseconds(180L, 0L),
				Easing = new CubicEaseOut()
			}
		};
		TransformOperations grow = TransformOperations.Parse("scale(" + hoverScale.ToString(CultureInfo.InvariantCulture) + ")");
		TransformOperations rest = TransformOperations.Parse("scale(1)");
		element.PointerEntered += (object? _, PointerEventArgs _) =>
		{
			element.RenderTransform = grow;
		};
		element.PointerExited += (object? _, PointerEventArgs _) =>
		{
			element.RenderTransform = rest;
		};
		element.GotFocus += (object? _, FocusChangedEventArgs args) =>
		{
			if (args.NavigationMethod != NavigationMethod.Pointer)
			{
				element.RenderTransform = grow;
			}
		};
		element.LostFocus += (object? _, FocusChangedEventArgs _) =>
		{
			element.RenderTransform = rest;
		};
	}

	private Control BuildCardTabs()
	{
		graphicsTabButton = TabButton("GRAPHICS", (object? _, RoutedEventArgs _) =>
		{
			ShowTab(0);
		});
		inputTabButton = TabButton("INPUT", (object? _, RoutedEventArgs _) =>
		{
			ShowTab(1);
		});
		extrasTabButton = TabButton("EXTRAS", (object? _, RoutedEventArgs _) =>
		{
			ShowTab(2);
		});
		extrasTabButton.IsVisible = LauncherEnvironment.IsNative;
		return new StackPanel
		{
			Orientation = Orientation.Horizontal,
			Spacing = 18.0,
			Children = 
			{
				(Control)graphicsTabButton,
				(Control)inputTabButton,
				(Control)extrasTabButton
			}
		};
	}

	private static Button TabButton(string text, EventHandler<RoutedEventArgs> click)
	{
		TextBlock item = new TextBlock
		{
			Text = text,
			FontSize = 16.0,
			FontWeight = FontWeight.DemiBold,
			LetterSpacing = 0.6
		};
		Border item2 = new Border
		{
			Height = 2.5,
			CornerRadius = new CornerRadius(2.0),
			Margin = new Thickness(0.0, 4.0, 0.0, 0.0)
		};
		StackPanel stackPanel = new StackPanel();
		stackPanel.Children.Add(item);
		stackPanel.Children.Add(item2);
		Button button = new Button();
		button.Content = stackPanel;
		button.Padding = new Thickness(2.0, 2.0, 2.0, 0.0);
		button.Background = Brushes.Transparent;
		button.BorderThickness = new Thickness(0.0);
		button.Cursor = new Cursor(StandardCursorType.Hand);
		button.Resources["ButtonBackgroundPointerOver"] = Brushes.Transparent;
		button.Resources["ButtonBackgroundPressed"] = Brushes.Transparent;
		button.Click += click;
		return button;
	}

	private static void MarkTab(Button button, bool active)
	{
		StackPanel stackPanel = (StackPanel)button.Content;
		((TextBlock)stackPanel.Children[0]).Opacity = (active ? 1.0 : 0.45);
		Border border = (Border)stackPanel.Children[1];
		IBrush background;
		if (!active)
		{
			IBrush transparent = Brushes.Transparent;
			background = transparent;
		}
		else
		{
			background = AccentBrush;
		}
		border.Background = background;
	}

	private Button[] CardTabs => LauncherEnvironment.IsNative ? [graphicsTabButton, inputTabButton, extrasTabButton] : [graphicsTabButton, inputTabButton];

	/// <summary>0 graphics, 1 input, 2 extras.</summary>
	private void ShowTab(int tab)
	{
		CancelCapture();
		cardTab = tab;
		graphicsBody.IsVisible = tab == 0;
		inputBody.IsVisible = tab == 1;
		extrasPage.IsVisible = tab == 2;
		graphicsActions.IsVisible = tab == 0;
		inputActions.IsVisible = tab == 1;
		cardSubtitle.IsVisible = tab != 1;
		cardSubtitle.Text = tab == 2 ? "Not in the original game. Also in the game itself, under PC Settings: F1, or Back and Start together." : "Display, rendering resolution, anti-aliasing and synchronization.";
		inputTopBar.IsVisible = tab == 1;
		for (int i = 0; i < CardTabs.Length; i++)
		{
			MarkTab(CardTabs[i], i == tab);
		}
		RebuildNavigation();
	}

	private void ShowInputPage(bool controller)
	{
		CancelCapture();
		RefreshPadCaps();
		controllerTab = controller;
		keyboardPage.IsVisible = !controller;
		controllerPage.IsVisible = controller;
		MarkSegment(keyboardTabButton, !controller);
		MarkSegment(controllerTabButton, controller);
		RebuildNavigation();
	}

	private void SetIconStyle(ButtonIconStyle style)
	{
		input.Icons = style;
		MarkSegment(xboxIconsButton, style == ButtonIconStyle.Xbox);
		MarkSegment(playStationIconsButton, style == ButtonIconStyle.PlayStation);
		RefreshInputGlyphs();
		SaveInput(null);
	}

	private void BuildExtrasBody()
	{
		foreach (NativeSettings.Extra extra in NativeSettings.Extras)
		{
			void Keep(object value)
			{
				try
				{
					NativeGame.Save(LauncherEnvironment.InstallRoot, [new(extra.Setting, value)]);
					SetStatus("Saved · applies the next time the game starts", SuccessBrush);
				}
				catch (Exception ex) when (ex is IOException or UnauthorizedAccessException)
				{
					SetStatus("Could not save: " + ex.Message, WarningBrush);
				}
			}
			Control control;
			if (extra.Choices.Length == 0)
			{
				string kept = NativeGame.Load(LauncherEnvironment.InstallRoot, extra.Setting) ?? "";
				TextBox box = new TextBox { Text = kept, MaxLength = 253, CornerRadius = new CornerRadius(10.0), VerticalContentAlignment = VerticalAlignment.Center };
				box.TextChanged += (object? _, TextChangedEventArgs _) =>
				{
					string text = (box.Text ?? "").Trim();
					if (text != kept) Keep(kept = text);
				};
				control = box;
			}
			else
			{
				ComboBox combo = new ComboBox
				{
					ItemsSource = extra.Choices.Select(choice => choice.Name).ToArray(),
					SelectedIndex = NativeSettings.Chosen(LauncherEnvironment.InstallRoot, extra)
				};
				combo.SelectionChanged += (object? _, SelectionChangedEventArgs _) => Keep(extra.Choices[combo.SelectedIndex].Value);
				control = combo;
			}
			extrasBody.RowDefinitions.Add(new RowDefinition(GridLength.Auto));
			AddSettingRow(extrasBody, extrasRows.Count, extra.Setting is "kernel.user_language" or "rb2.frame_rate" or "rb2.fsr" or "rb2.soft_bloom" or "rb2.sharper_image" or "gpu.anisotropic_override" or "rb2.rising_rocks" or "rb2.raging_rain" or "rb2.planet_destruction" ? Icons.Grid : Icons.Gamepad, extra.Title, extra.Hint, control, separator: extra != NativeSettings.Extras[^1]);
			extrasRows.Add([control]);
		}
	}

	private Control BuildInputBody()
	{
		keyboardTabButton = SegmentButton("Keyboard", Icons.Keyboard, (object? _, RoutedEventArgs _) =>
		{
			ShowInputPage(controller: false);
		});
		controllerTabButton = SegmentButton("Controller", Icons.Gamepad, (object? _, RoutedEventArgs _) =>
		{
			ShowInputPage(controller: true);
		});
		controllerTabButton.IsVisible = !LauncherEnvironment.IsNative;  // it cannot swap a controller's buttons yet
		Border item = Segment(keyboardTabButton, controllerTabButton);
		xboxIconsButton = SegmentButton("Xbox", null, (object? _, RoutedEventArgs _) =>
		{
			SetIconStyle(ButtonIconStyle.Xbox);
		});
		playStationIconsButton = SegmentButton("PlayStation", null, (object? _, RoutedEventArgs _) =>
		{
			SetIconStyle(ButtonIconStyle.PlayStation);
		});
		StackPanel stackPanel = new StackPanel
		{
			Orientation = Orientation.Horizontal,
			Spacing = 8.0,
			VerticalAlignment = VerticalAlignment.Center
		};
		stackPanel.Children.Add(new TextBlock
		{
			Text = "Button icons",
			FontSize = 11.0,
			Opacity = 0.55,
			VerticalAlignment = VerticalAlignment.Center
		});
		stackPanel.Children.Add(Segment(xboxIconsButton, playStationIconsButton));
		Grid grid = new Grid
		{
			Margin = new Thickness(0.0, 4.0, 0.0, 2.0),
			IsVisible = false
		};
		grid.ColumnDefinitions.Add(new ColumnDefinition(GridLength.Star));
		grid.ColumnDefinitions.Add(new ColumnDefinition(GridLength.Auto));
		grid.Children.Add(item);
		Grid.SetColumn(stackPanel, 1);
		grid.Children.Add(stackPanel);
		keyboardPage = BuildKeyboardPage();
		controllerPage = BuildControllerPage();
		Panel panel = new Panel();
		panel.Children.Add(keyboardPage);
		panel.Children.Add(controllerPage);
		inputTopBar = grid;
		inputBody = new Panel
		{
			IsVisible = false,
			Height = 334.0,
			Margin = new Thickness(0.0, 4.0, 0.0, 0.0)
		};
		inputBody.Children.Add(panel);
		MarkSegment(xboxIconsButton, input.Icons == ButtonIconStyle.Xbox);
		MarkSegment(playStationIconsButton, input.Icons == ButtonIconStyle.PlayStation);
		MarkSegment(keyboardTabButton, active: true);
		MarkSegment(controllerTabButton, active: false);
		controllerPage.IsVisible = false;
		return inputBody;
	}

	private Panel BuildKeyboardPage()
	{
		Grid grid = new Grid
		{
			ColumnSpacing = 22.0
		};
		grid.ColumnDefinitions.Add(new ColumnDefinition(GridLength.Star));
		grid.ColumnDefinitions.Add(new ColumnDefinition(GridLength.Star));
		int num = InputSettings.KeyboardControls.Length / 2;
		StackPanel[] array = new StackPanel[2];
		for (int i = 0; i < 2; i++)
		{
			array[i] = new StackPanel
			{
				Spacing = 1.0
			};
			Grid.SetColumn(array[i], i);
			grid.Children.Add(array[i]);
		}
		List<Button>[] array2 = new List<Button>[2]
		{
			new List<Button>(),
			new List<Button>()
		};
		for (int j = 0; j < InputSettings.KeyboardControls.Length; j++)
		{
			KeyboardControl control = InputSettings.KeyboardControls[j];
			int num2 = ((j >= num) ? 1 : 0);
			Grid grid2 = new Grid
			{
				Height = 23.0
			};
			grid2.ColumnDefinitions.Add(new ColumnDefinition(new GridLength(32.0)));
			grid2.ColumnDefinitions.Add(new ColumnDefinition(GridLength.Star));
			grid2.ColumnDefinitions.Add(new ColumnDefinition(new GridLength(112.0)));
			ContentControl item = new ContentControl
			{
				Tag = control,
				VerticalAlignment = VerticalAlignment.Center
			};
			grid2.Children.Add(item);
			TextBlock textBlock = new TextBlock
			{
				Text = control.Label,
				FontSize = 12.0,
				Opacity = 0.82,
				VerticalAlignment = VerticalAlignment.Center
			};
			Grid.SetColumn(textBlock, 1);
			grid2.Children.Add(textBlock);
			Button button = CapButton((object? _, RoutedEventArgs _) =>
			{
				StartKeyCapture(control.Id);
			});
			button.Tag = control.Id;
			Grid.SetColumn(button, 2);
			grid2.Children.Add(button);
			keyCaps[control.Id] = button;
			array2[num2].Add(button);
			array[num2].Children.Add(grid2);
		}
		for (int num3 = 0; num3 < num; num3++)
		{
			keyboardRows.Add(new Control[2]
			{
				array2[0][num3],
				array2[1][num3]
			});
		}
		RefreshKeyCaps();
		RefreshInputGlyphs(grid);
		return grid;
	}

	private Panel BuildControllerPage()
	{
		Grid grid = new Grid
		{
			ColumnSpacing = 20.0
		};
		grid.ColumnDefinitions.Add(new ColumnDefinition(new GridLength(330.0)));
		grid.ColumnDefinitions.Add(new ColumnDefinition(GridLength.Star));
		StackPanel stackPanel = new StackPanel
		{
			Spacing = 1.0
		};
		PadButton[] values = Enum.GetValues<PadButton>();
		foreach (PadButton button in values)
		{
			Grid grid2 = new Grid
			{
				Height = 19.5
			};
			grid2.ColumnDefinitions.Add(new ColumnDefinition(new GridLength(30.0)));
			grid2.ColumnDefinitions.Add(new ColumnDefinition(GridLength.Star));
			grid2.ColumnDefinitions.Add(new ColumnDefinition(new GridLength(96.0)));
			grid2.Children.Add(new ContentControl
			{
				Tag = button,
				VerticalAlignment = VerticalAlignment.Center
			});
			TextBlock textBlock = new TextBlock
			{
				Text = InputSettings.ActionHint(button),
				FontSize = 11.5,
				Opacity = 0.82,
				VerticalAlignment = VerticalAlignment.Center
			};
			Grid.SetColumn(textBlock, 1);
			grid2.Children.Add(textBlock);
			Button button2 = CapButton((object? _, RoutedEventArgs _) =>
			{
				StartPadCapture(button);
			});
			button2.Height = 18.5;
			button2.Tag = button;
			Grid.SetColumn(button2, 2);
			grid2.Children.Add(button2);
			padCaps[button] = button2;
			controllerRows.Add(new Control[1] { button2 });
			stackPanel.Children.Add(grid2);
		}
		grid.Children.Add(stackPanel);
		StackPanel stackPanel2 = new StackPanel
		{
			Spacing = 10.0,
			Margin = new Thickness(0.0, 4.0, 0.0, 0.0)
		};
		stackPanel2.Children.Add(new TextBlock
		{
			Text = "HOW IT WORKS",
			FontSize = 12.0,
			FontWeight = FontWeight.DemiBold,
			LetterSpacing = 0.6,
			Opacity = 0.9
		});
		string[] array = new string[7] { "Click a row (or press A on it), then press the controller button you want for it.", "Left: the game's button, with its battle action. Right: the button that presses it.", "Picking a button another row uses swaps the two, so nothing is lost.", "The sticks stay as they are.", "Battle actions (Melee, Ki Blast...) can still be changed in game: Options > Controller.", "Applies to every controller. Reset puts every button back.", "Changes apply the next time the game starts." };
		foreach (string text in array)
		{
			stackPanel2.Children.Add(new TextBlock
			{
				Text = text,
				FontSize = 11.5,
				Opacity = 0.62,
				TextWrapping = TextWrapping.Wrap
			});
		}
		Border border = new Border
		{
			Background = new SolidColorBrush(Color.FromArgb(70, 0, 0, 0)),
			BorderBrush = new SolidColorBrush(Color.FromArgb(26, byte.MaxValue, byte.MaxValue, byte.MaxValue)),
			BorderThickness = new Thickness(0.65),
			CornerRadius = new CornerRadius(12.0),
			Padding = new Thickness(16.0, 12.0, 16.0, 12.0),
			VerticalAlignment = VerticalAlignment.Top,
			Child = stackPanel2
		};
		Grid.SetColumn(border, 1);
		grid.Children.Add(border);
		RefreshPadCaps();
		RefreshInputGlyphs(grid);
		return grid;
	}

	private Button CapButton(EventHandler<RoutedEventArgs> click)
	{
		Button button = new Button();
		button.Height = 21.0;
		button.HorizontalAlignment = HorizontalAlignment.Stretch;
		button.HorizontalContentAlignment = HorizontalAlignment.Center;
		button.VerticalContentAlignment = VerticalAlignment.Center;
		button.Padding = new Thickness(8.0, 0.0, 8.0, 0.0);
		button.Background = CapFill;
		button.BorderBrush = CapBorder;
		button.BorderThickness = new Thickness(0.65);
		button.CornerRadius = new CornerRadius(7.0);
		button.FontSize = 12.0;
		button.Click += click;
		return button;
	}

	private static Button SegmentButton(string text, Geometry? icon, EventHandler<RoutedEventArgs> click)
	{
		StackPanel stackPanel = new StackPanel
		{
			Orientation = Orientation.Horizontal,
			Spacing = 7.0,
			VerticalAlignment = VerticalAlignment.Center
		};
		if (icon != null)
		{
			stackPanel.Children.Add(IconPath(icon, 15.0, Brushes.White));
		}
		stackPanel.Children.Add(new TextBlock
		{
			Text = text,
			FontSize = 12.5,
			VerticalAlignment = VerticalAlignment.Center
		});
		Button button = new Button();
		button.Content = stackPanel;
		button.Height = 30.0;
		button.Padding = new Thickness(12.0, 0.0, 12.0, 0.0);
		button.CornerRadius = new CornerRadius(8.0);
		button.BorderThickness = new Thickness(0.0);
		button.VerticalContentAlignment = VerticalAlignment.Center;
		button.Click += click;
		return button;
	}

	private static Border Segment(params Button[] buttons)
	{
		StackPanel stackPanel = new StackPanel
		{
			Orientation = Orientation.Horizontal,
			Spacing = 3.0
		};
		foreach (Button item in buttons)
		{
			stackPanel.Children.Add(item);
		}
		return new Border
		{
			Background = new SolidColorBrush(Color.FromArgb(150, 12, 7, 10)),
			BorderBrush = CapBorder,
			BorderThickness = new Thickness(0.65),
			CornerRadius = new CornerRadius(10.0),
			Padding = new Thickness(3.0),
			HorizontalAlignment = HorizontalAlignment.Left,
			Child = stackPanel
		};
	}

	private static void MarkSegment(Button button, bool active)
	{
		IBrush background;
		if (!active)
		{
			IBrush transparent = Brushes.Transparent;
			background = transparent;
		}
		else
		{
			background = AccentBrush;
		}
		button.Background = background;
		button.Opacity = (active ? 1.0 : 0.7);
	}

	private void RefreshKeyCaps()
	{
		foreach (var (text2, button2) in keyCaps)
		{
			bool flag = capturingKey == text2;
			button2.Content = (flag ? "Press a key…" : KeyNames.Display(input.Keys[text2]));
			button2.BorderBrush = (flag ? AccentHotBrush : CapBorder);
			IBrush foreground;
			if (!flag)
			{
				IBrush white = Brushes.White;
				foreground = white;
			}
			else
			{
				foreground = AccentHotBrush;
			}
			button2.Foreground = foreground;
		}
	}

	private void RefreshPadCaps()
	{
		foreach (KeyValuePair<PadButton, Button> padCap in padCaps)
		{
			padCap.Deconstruct(out var key, out var value);
			PadButton padButton = key;
			Button button = value;
			PadButton? padButton2 = capturingPad;
			key = padButton;
			bool flag = padButton2 == key;
			button.BorderBrush = (flag ? AccentHotBrush : CapBorder);
			if (flag)
			{
				button.Content = new TextBlock
				{
					Text = "Press a button…",
					FontSize = 11.0,
					Foreground = AccentHotBrush
				};
				continue;
			}
			PadButton padButton3 = input.Controller[(int)padButton];
			StackPanel stackPanel = new StackPanel
			{
				Orientation = Orientation.Horizontal,
				Spacing = 6.0
			};
			stackPanel.Children.Add(Glyph(padButton3, input.Icons, 15.0));
			stackPanel.Children.Add(new TextBlock
			{
				Text = PadNames.Label(padButton3, input.Icons),
				FontSize = 11.0,
				Opacity = ((padButton3 == padButton) ? 0.7 : 1.0),
				VerticalAlignment = VerticalAlignment.Center
			});
			button.Content = stackPanel;
		}
	}

	private void RefreshInputGlyphs(Control? root = null)
	{
		Control[] array = ((root != null) ? new Control[1] { root } : new Control[2] { keyboardPage, controllerPage });
		foreach (Control control in array)
		{
			if (control == null)
			{
				continue;
			}
			using IEnumerator<ContentControl> enumerator = control.GetLogicalDescendants().OfType<ContentControl>().GetEnumerator();
			ContentControl contentControl;
			object content;
			for (; enumerator.MoveNext(); contentControl.Content = content)
			{
				ContentControl current = enumerator.Current;
				contentControl = current;
				object tag = current.Tag;
				if (tag is KeyboardControl { Button: var button } keyboardControl)
				{
					if (button.HasValue)
					{
						PadButton valueOrDefault = button.GetValueOrDefault();
						content = Glyph(valueOrDefault, input.Icons, 18.0);
						continue;
					}
					string stick = keyboardControl.Stick;
					if (stick != null)
					{
						string arrow = keyboardControl.Arrow;
						if (arrow != null)
						{
							content = StickGlyph(stick, arrow, input.Icons, 18.0);
							continue;
						}
					}
				}
				else if (tag is PadButton button2)
				{
					content = Glyph(button2, input.Icons, 17.0);
					continue;
				}
				content = current.Content;
			}
		}
		if (root == null)
		{
			RefreshPadCaps();
		}
	}

	private void SaveInput(string? message)
	{
		try
		{
			input.Save();
			if (LauncherEnvironment.IsNative)
			{
				NativeSettings.Save(LauncherEnvironment.InstallRoot, settings, input);
			}
			if (message != null)
			{
				SetStatus(message + " · applies the next time the game starts", SuccessBrush);
			}
		}
		catch (Exception ex) when ((ex is IOException || ex is UnauthorizedAccessException) ? true : false)
		{
			SetStatus("Could not save the controls", WarningBrush);
			ShowMessage("Save failed", "Config\\Input.ini could not be written: " + ex.Message);
		}
	}

	private void ResetInput()
	{
		CancelCapture();
		if (controllerTab)
		{
			input.ResetController();
		}
		else
		{
			input.ResetKeyboard();
		}
		RefreshKeyCaps();
		RefreshPadCaps();
		SaveInput(controllerTab ? "Controller buttons reset" : "Keyboard keys reset");
	}

	private void StartKeyCapture(string id)
	{
		if (capturingKey == id)
		{
			CancelCapture();
			return;
		}
		CancelCapture();
		capturingKey = id;
		RefreshKeyCaps();
		ArmCaptureTimeout();
	}

	private void StartPadCapture(PadButton button)
	{
		if (capturingPad == button)
		{
			CancelCapture();
			return;
		}
		CancelCapture();
		if (!gamepad.Connected)
		{
			SetStatus("Connect a controller first", WarningBrush);
			return;
		}
		capturingPad = button;
		padHeldAtCapture = gamepad.HeldButtons;
		RefreshPadCaps();
		ArmCaptureTimeout();
	}

	private void ArmCaptureTimeout()
	{
		captureTimeout?.Stop();
		captureTimeout = new DispatcherTimer(TimeSpan.FromSeconds(8L), DispatcherPriority.Normal, (object? _, EventArgs _) =>
		{
			CancelCapture();
		});
		captureTimeout.Start();
	}

	private void CancelCapture()
	{
		captureTimeout?.Stop();
		captureTimeout = null;
		if (capturingKey == null)
		{
			PadButton? padButton = capturingPad;
			if (!padButton.HasValue)
			{
				return;
			}
		}
		capturingKey = null;
		capturingPad = null;
		RefreshKeyCaps();
		RefreshPadCaps();
	}

	private void OnCaptureKeyDown(object? sender, KeyEventArgs args)
	{
		string id = capturingKey;
		if (id == null)
		{
			return;
		}
		args.Handled = true;
		if (args.Key == Key.Escape)
		{
			CancelCapture();
			return;
		}
		string text = KeyNames.FromKey(args.Key);
		if (text == null || (LauncherEnvironment.IsNative && !NativeSettings.Knows(text)))
		{
			Key key = args.Key;
			bool flag = ((key == Key.F10 || (uint)(key - 120) <= 1u || key == Key.System) ? true : false);
			SetStatus(flag ? "Alt and F10 do not reach the game: pick another key" : "That key cannot be used: pick another one", WarningBrush);
			return;
		}
		Button control = keyCaps[id];
		input.SetKey(id, text);
		CancelCapture();
		RefreshKeyCaps();
		SaveInput(InputSettings.KeyboardControls.First((KeyboardControl c) => c.Id == id).Label + ": " + KeyNames.Display(text));
		Focus(control);
	}

	private bool PollPadCapture()
	{
		PadButton? padButton = capturingPad;
		if (padButton.HasValue)
		{
			PadButton valueOrDefault = padButton.GetValueOrDefault();
			ushort heldButtons = gamepad.HeldButtons;
			padHeldAtCapture &= heldButtons;
			ushort num = (ushort)(heldButtons & ~padHeldAtCapture);
			if (num == 0)
			{
				return true;
			}
			PadButton padButton2 = GamepadInput.FirstButton(num);
			Button control = padCaps[valueOrDefault];
			input.SetPad(valueOrDefault, padButton2);
			CancelCapture();
			RefreshPadCaps();
			SaveInput(PadNames.Label(valueOrDefault, input.Icons) + " is now pressed by " + PadNames.Label(padButton2, input.Icons));
			Focus(control);
			return true;
		}
		return false;
	}

	private void RebuildNavigation()
	{
		List<Control[]> list = new List<Control[]>();
		list.Add(topRow);
		list.Add(CardTabs);
		List<Control[]> list2 = list;
		if (inputTab)
		{
			list2.Add(new Control[5] { keyboardTabButton, controllerTabButton, xboxIconsButton, playStationIconsButton, inputResetButton });
			list2.AddRange(controllerTab ? controllerRows : keyboardRows);
		}
		else if (cardTab == 2)
		{
			list2.AddRange(extrasRows);
		}
		else
		{
			list2.AddRange(graphicsRows);
		}
		list2.AddRange(footerRows);
		navigationRows = list2;
	}

	public static Control Glyph(PadButton button, ButtonIconStyle style, double size)
	{
		bool flag = style == ButtonIconStyle.PlayStation;
		switch (button)
		{
		case PadButton.A:
		case PadButton.B:
		case PadButton.X:
		case PadButton.Y:
			if (!flag)
			{
				return XboxFace(button, size);
			}
			return PsFace(button, size);
		case PadButton.LB:
		case PadButton.RB:
		case PadButton.LT:
		case PadButton.RT:
		{
			string text2 = PadNames.Label(button, style);
			bool flag2 = (uint)(button - 6) <= 1u;
			bool flag3 = flag2;
			return Pill(text2, size, flag3 ? new CornerRadius(size * 0.45, size * 0.45, size * 0.18, size * 0.18) : new CornerRadius(size * 0.2));
		}
		case PadButton.LS:
		case PadButton.RS:
		{
			string text3;
			if (flag)
			{
				text3 = ((button == PadButton.LS) ? "L3" : "R3");
			}
			else
			{
				text3 = ((button == PadButton.LS) ? "LS" : "RS");
			}
			return Disc(text3, size);
		}
		case PadButton.Start:
		case PadButton.Back:
		{
			string text;
			if (flag)
			{
				text = ((button == PadButton.Start) ? "OPT" : "SHR");
			}
			else
			{
				text = ((button == PadButton.Start) ? "MENU" : "VIEW");
			}
			return Pill(text, size, new CornerRadius(size * 0.5), small: true);
		}
		default:
			return Dpad(button, size);
		}
	}

	private static Control StickGlyph(string stick, string arrow, ButtonIconStyle style, double size)
	{
		Grid grid = new Grid
		{
			Width = size + 8.0,
			Height = size
		};
		Border border = Disc((style == ButtonIconStyle.PlayStation) ? stick : (stick + "S"), size);
		border.HorizontalAlignment = HorizontalAlignment.Left;
		grid.Children.Add(border);
		string s = arrow switch
		{
			"up" => "M4 0 L8 5 H0 Z", 
			"down" => "M0 0 H8 L4 5 Z", 
			"left" => "M0 4 L5 0 V8 Z", 
			_ => "M0 0 L5 4 L0 8 Z", 
		};
		grid.Children.Add(new Avalonia.Controls.Shapes.Path
		{
			Data = Geometry.Parse(s),
			Fill = AccentHotBrush,
			Width = 7.0,
			Height = 7.0,
			Stretch = Stretch.Uniform,
			HorizontalAlignment = HorizontalAlignment.Right,
			VerticalAlignment = ((arrow == "down") ? VerticalAlignment.Bottom : ((arrow == "up") ? VerticalAlignment.Top : VerticalAlignment.Center))
		});
		return grid;
	}

	private static Control XboxFace(PadButton button, double size)
	{
		Color color = button switch
		{
			PadButton.A => XboxA, 
			PadButton.B => XboxB, 
			PadButton.X => XboxX, 
			_ => XboxY, 
		};
		return new Border
		{
			Width = size,
			Height = size,
			CornerRadius = new CornerRadius(size / 2.0),
			Background = GlyphDark,
			BorderBrush = new SolidColorBrush(color),
			BorderThickness = new Thickness(1.2),
			Child = new TextBlock
			{
				Text = PadNames.Name(button),
				FontSize = size * 0.58,
				FontWeight = FontWeight.Bold,
				Foreground = new SolidColorBrush(color),
				HorizontalAlignment = HorizontalAlignment.Center,
				VerticalAlignment = VerticalAlignment.Center
			}
		};
	}

	private static Control PsFace(PadButton button, double size)
	{
		var (color, s) = button switch
		{
			PadButton.A => (PsCross, "M3 3 L13 13 M13 3 L3 13"), 
			PadButton.B => (PsCircle, "M8 3 A5 5 0 1 1 7.99 3 Z"), 
			PadButton.X => (PsSquare, "M3.5 3.5 H12.5 V12.5 H3.5 Z"), 
			_ => (PsTriangle, "M8 2.6 L13.4 12.4 H2.6 Z"), 
		};
		return new Grid
		{
			Width = size,
			Height = size,
			Children = 
			{
				(Control)new Ellipse
				{
					Fill = GlyphDark,
					Stroke = GlyphEdge,
					StrokeThickness = 0.8
				},
				(Control)new Avalonia.Controls.Shapes.Path
				{
					Data = Geometry.Parse(s),
					Stroke = new SolidColorBrush(color),
					StrokeThickness = 1.7,
					StrokeLineCap = PenLineCap.Round,
					Width = size * 0.6,
					Height = size * 0.6,
					Stretch = Stretch.Uniform,
					HorizontalAlignment = HorizontalAlignment.Center,
					VerticalAlignment = VerticalAlignment.Center
				}
			}
		};
	}

	private static Control Pill(string text, double size, CornerRadius radius, bool small = false)
	{
		return new Border
		{
			MinWidth = size * 1.35,
			Height = size * 0.86,
			CornerRadius = radius,
			Background = new SolidColorBrush(Color.FromArgb(byte.MaxValue, 222, 222, 226)),
			Padding = new Thickness(3.0, 0.0, 3.0, 0.0),
			VerticalAlignment = VerticalAlignment.Center,
			HorizontalAlignment = HorizontalAlignment.Left,
			Child = new TextBlock
			{
				Text = text,
				FontSize = size * (small ? 0.38 : 0.5),
				FontWeight = FontWeight.Bold,
				Foreground = new SolidColorBrush(Color.FromArgb(byte.MaxValue, 24, 22, 26)),
				HorizontalAlignment = HorizontalAlignment.Center,
				VerticalAlignment = VerticalAlignment.Center
			}
		};
	}

	private static Border Disc(string text, double size)
	{
		return new Border
		{
			Width = size,
			Height = size,
			CornerRadius = new CornerRadius(size / 2.0),
			Background = GlyphDark,
			BorderBrush = GlyphEdge,
			BorderThickness = new Thickness(1.2),
			Child = new TextBlock
			{
				Text = text,
				FontSize = size * 0.42,
				FontWeight = FontWeight.Bold,
				HorizontalAlignment = HorizontalAlignment.Center,
				VerticalAlignment = VerticalAlignment.Center
			}
		};
	}

	private static Control Dpad(PadButton button, double size)
	{
		string s = button switch
		{
			PadButton.DpadUp => "M6 1 H10 V6 H6 Z", 
			PadButton.DpadDown => "M6 10 H10 V15 H6 Z", 
			PadButton.DpadLeft => "M1 6 H6 V10 H1 Z", 
			_ => "M10 6 H15 V10 H10 Z", 
		};
		Canvas canvas = new Canvas
		{
			Width = 16.0,
			Height = 16.0
		};
		canvas.Children.Add(new Avalonia.Controls.Shapes.Path
		{
			Data = Geometry.Parse("M6 1 H10 V6 H15 V10 H10 V15 H6 V10 H1 V6 H6 Z"),
			Fill = GlyphDark,
			Stroke = GlyphEdge,
			StrokeThickness = 0.8
		});
		canvas.Children.Add(new Avalonia.Controls.Shapes.Path
		{
			Data = Geometry.Parse(s),
			Fill = Brushes.White
		});
		return new Viewbox
		{
			Width = size,
			Height = size,
			Stretch = Stretch.Uniform,
			Child = canvas
		};
	}

	public void ShowInputForPreview(bool controller, bool playStation)
	{
		ShowTab(1);
		if (playStation)
		{
			SetIconStyleForPreview(ButtonIconStyle.PlayStation);
		}
		ShowInputPage(controller);
	}

	private void SetIconStyleForPreview(ButtonIconStyle style)
	{
		input.Icons = style;
		MarkSegment(xboxIconsButton, style == ButtonIconStyle.Xbox);
		MarkSegment(playStationIconsButton, style == ButtonIconStyle.PlayStation);
		RefreshInputGlyphs();
	}

	private async Task RunInstallTestIfAsked()
	{
		if (!string.IsNullOrEmpty(InstallTestSource))
		{
			bool before = installRow.IsVisible;
			await Install(InstallTestSource);
			string environmentVariable = Environment.GetEnvironmentVariable("RB2_INSTALL_TEST_REPORT");
			if (!string.IsNullOrEmpty(environmentVariable))
			{
				File.WriteAllLines(environmentVariable, new string[8]
				{
					$"row shown before: {before}",
					$"row shown after: {installRow.IsVisible}",
					$"installed: {GameInstaller.IsInstalled()}",
					$"content ready: {ContentService.IsReady()}",
					"status: " + statusText.Text,
					$"play enabled: {playButton.IsEnabled}",
					$"buttons enabled: {installIsoButton.IsEnabled} {installFolderButton.IsEnabled}",
					"error: " + (installError ?? "none")
				});
			}
			Close();
		}
	}

	private Control BuildInstallRow()
	{
		StackPanel stackPanel = new StackPanel
		{
			Spacing = 6.0
		};
		StackPanel stackPanel2 = new StackPanel
		{
			Orientation = Orientation.Horizontal,
			Spacing = 10.0
		};
		installText.Text = "Install the game";
		installText.FontSize = 14.0;
		installText.FontWeight = FontWeight.DemiBold;
		installText.VerticalAlignment = VerticalAlignment.Center;
		installText.Margin = new Thickness(0.0, 0.0, 4.0, 0.0);
		stackPanel2.Children.Add(installText);
		installIsoButton = GhostButton("Select ISO", Icons.Disc, (object? _, RoutedEventArgs _) =>
		{
			InstallClicked(folder: false);
		});
		installFolderButton = GhostButton("Select folder", Icons.Folder, (object? _, RoutedEventArgs _) =>
		{
			InstallClicked(folder: true);
		});
		stackPanel2.Children.Add(installIsoButton);
		stackPanel2.Children.Add(installFolderButton);
		stackPanel.Children.Add(stackPanel2);
		installHint.Text = LauncherEnvironment.IsNative ? "Your disc image of the USA version (first release), or a folder with its files. It must stay where it is." : "Your Dragon Ball: Raging Blast 2 (USA) (Rev 1) Xbox 360 disc image, or a folder with its files (about 5.5 GB).";
		installHint.FontSize = 12.0;
		installHint.Opacity = 0.72;
		installHint.TextTrimming = TextTrimming.CharacterEllipsis;
		stackPanel.Children.Add(installHint);
		installProgress.Height = 5.0;
		installProgress.Minimum = 0.0;
		installProgress.Maximum = 1.0;
		installProgress.CornerRadius = new CornerRadius(3.0);
		installProgress.Foreground = AccentBrush;
		installProgress.Background = new SolidColorBrush(Color.FromArgb(50, byte.MaxValue, byte.MaxValue, byte.MaxValue));
		installProgress.Width = 520.0;
		installProgress.HorizontalAlignment = HorizontalAlignment.Left;
		installProgress.IsVisible = false;
		stackPanel.Children.Add(installProgress);
		installRow.Child = stackPanel;
		installRow.IsVisible = false;
		return installRow;
	}

	private void RefreshInstallState()
	{
		bool flag = GameInstaller.IsInstalled();
		installRow.IsVisible = !flag;
		if (!flag)
		{
			SetStatus("The game's files are not installed yet", WarningBrush);
		}
	}

	private async Task InstallClicked(bool folder)
	{
		if (!updating && !launching)
		{
			string text = ((!folder) ? (await StorageProvider.OpenFilePickerAsync(new FilePickerOpenOptions
			{
				Title = "Choose the disc image of " + GameInstaller.RequiredGame,
				AllowMultiple = false,
				FileTypeFilter = new _003C_003Ez__ReadOnlyArray<FilePickerFileType>(new FilePickerFileType[2]
				{
					new FilePickerFileType("Xbox 360 disc image")
					{
						Patterns = new _003C_003Ez__ReadOnlyArray<string>(new string[2] { "*.iso", "*.xiso" })
					},
					new FilePickerFileType("All files")
					{
						Patterns = new _003C_003Ez__ReadOnlySingleElementList<string>("*")
					}
				})
			})).FirstOrDefault()?.TryGetLocalPath() : (await StorageProvider.OpenFolderPickerAsync(new FolderPickerOpenOptions
			{
				Title = "Choose the folder with the game's files (default.xex)",
				AllowMultiple = false
			})).FirstOrDefault()?.TryGetLocalPath());
			if (text != null)
			{
				await Install(text);
			}
		}
	}

	private async Task Install(string source)
	{
		bool installedNow = false;
		updating = true;
		Button button = playButton;
		Button button2 = installIsoButton;
		bool flag = (installFolderButton.IsEnabled = false);
		bool isEnabled = (button2.IsEnabled = flag);
		button.IsEnabled = isEnabled;
		installProgress.Value = 0.0;
		installProgress.IsVisible = true;
		SetStatus("Checking the game files…", Brushes.White);
		try
		{
			string result = await GameInstaller.InstallAsync(source, LauncherEnvironment.InstallRoot, new Progress<GameInstaller.Progress>((GameInstaller.Progress p) =>
			{
				installProgress.Value = p.Share;
				SetStatus($"{p.Stage}  {p.Share * 100.0:F0}%", Brushes.White);
			}));
			installRow.IsVisible = false;
			ShowArtwork();
			SetStatus("Game installed. Press PLAY.", SuccessBrush);
			UpdateService.LogInstall(result);
			installedNow = true;
		}
		catch (Exception ex) when ((ex is IOException || ex is InvalidDataException || ex is UnauthorizedAccessException || ex is InvalidOperationException || ex is NotSupportedException) ? true : false)
		{
			UpdateService.LogUpdateError("game install", "install", ex);
			SetStatus("The game was not installed", WarningBrush);
			installError = UpdateService.ExplainUpdateError(ex, "install");
			if (string.IsNullOrEmpty(InstallTestSource))
			{
				await ShowMessage("The game could not be installed", installError);
			}
		}
		finally
		{
			updating = false;
			installProgress.IsVisible = false;
			Button button3 = playButton;
			Button button4 = installIsoButton;
			flag = (installFolderButton.IsEnabled = true);
			isEnabled = (button4.IsEnabled = flag);
			button3.IsEnabled = isEnabled;
		}
		if (installedNow && !ContentService.IsReady())
		{
			if ((object)manifest == null)
			{
				manifest = await UpdateService.FetchAsync();
			}
			if ((object)manifest?.Content != null)
			{
				await UpdateContent();
			}
			else
			{
				SetStatus("Game installed. Connect to the internet: the launcher downloads the game's content next.", WarningBrush);
			}
		}
	}

	public void ShowInstallForPreview()
	{
		installRow.IsVisible = true;
		installProgress.IsVisible = true;
		installProgress.Value = 0.42;
		SetStatus("Unpacking characters…  42%", Brushes.White);
	}

	private async Task<bool> ChooseStartingSave()
	{
		if (LauncherEnvironment.IsNative ? NativeGame.Saves(LauncherEnvironment.InstallRoot).Length > 0 : File.Exists(System.IO.Path.Combine(AssetsFolder, "DB_SAVE")) || !HasCompletedSave)
		{
			return true;
		}
		string choice = SaveChoiceTest;
		if (string.IsNullOrEmpty(choice))
		{
			await ShowNewSaveQuestion((string picked) =>
			{
				choice = picked;
			});
		}
		string text = choice;
		if ((!(text == "new") && !(text == "completed")) || 1 == 0)
		{
			return false;
		}
		try
		{
			if (LauncherEnvironment.IsNative)
			{
				NativeGame.UnlockAll(LauncherEnvironment.InstallRoot, choice == "completed");
				return true;
			}
			string text2 = System.IO.Path.Combine(LauncherEnvironment.InstallRoot, "Config");
			Directory.CreateDirectory(text2);
			File.WriteAllText(System.IO.Path.Combine(text2, "Save.ini"), "[save]\nnew_save = " + choice + "\n");
		}
		catch (Exception ex) when ((ex is IOException || ex is UnauthorizedAccessException) ? true : false)
		{
			await ShowMessage("The choice could not be saved", ex.Message);
			return false;
		}
		return true;
	}

	public void ShowNewSaveForPreview()
	{
		ShowNewSaveQuestion((string _) =>
		{
		});
	}

	public void ShowUnlockForPreview()
	{
		ShowUnlockQuestion(() =>
		{
		});
	}

	public static string? UnlockEverything(string root)
	{
		if (NativeGame.Program(root) != null)
		{
			return NativeGame.UnlockAll(root, true);
		}
		string assets = System.IO.Path.Combine(root, "assets");
		string? sourceFileName = new string[2] { "DB_SAVE.completed", "DB_SAVE.default" }.Select((string n) => System.IO.Path.Combine(assets, n)).FirstOrDefault(File.Exists) ?? throw new FileNotFoundException("The completed save (assets\\DB_SAVE.completed) is not in the game folder. Update the game, then try again.");
		string text = System.IO.Path.Combine(assets, "DB_SAVE");
		string text2 = null;
		if (File.Exists(text))
		{
			text2 = $"DB_SAVE.backup_{DateTime.Now:yyyy-MM-dd_HHmmss}";
			File.Move(text, System.IO.Path.Combine(assets, text2));
		}
		File.Copy(sourceFileName, text);
		string text3 = System.IO.Path.Combine(root, "Config");
		Directory.CreateDirectory(text3);
		File.WriteAllText(System.IO.Path.Combine(text3, "Save.ini"), "[save]\nnew_save = completed\n");
		return text2;
	}

	private static bool GameRunning()
	{
		string text = NativeGame.Program(LauncherEnvironment.InstallRoot) ?? System.IO.Path.Combine(LauncherEnvironment.InstallRoot, "Raging Blast 2.exe");
		Process[] processesByName = Process.GetProcessesByName(System.IO.Path.GetFileNameWithoutExtension(text));
		foreach (Process process in processesByName)
		{
			try
			{
				if (string.Equals(process.MainModule?.FileName, text, StringComparison.OrdinalIgnoreCase))
				{
					return true;
				}
			}
			catch (Exception ex) when ((ex is Win32Exception || ex is InvalidOperationException) ? true : false)
			{
			}
			finally
			{
				process.Dispose();
			}
		}
		return false;
	}

	private async Task UnlockEverythingClicked()
	{
		if (updating || launching)
		{
			return;
		}
		if (GameRunning())
		{
			await ShowMessage("Close the game first", "Unlocking everything changes the save: close Raging Blast 2, then try again.");
			return;
		}
		bool confirmed = false;
		await ShowUnlockQuestion(() =>
		{
			confirmed = true;
		});
		if (!confirmed)
		{
			return;
		}
		try
		{
			string text = UnlockEverything(LauncherEnvironment.InstallRoot);
			SetStatus(LauncherEnvironment.IsNative ? "Everything is unlocked from the next start. It stays once the game has saved." : (text == null) ? "Everything unlocked" : ("Everything unlocked. Your old save is assets\\" + text), SuccessBrush);
		}
		catch (Exception ex) when ((ex is IOException || ex is UnauthorizedAccessException) ? true : false)
		{
			await ShowMessage("Nothing was changed", ex.Message);
		}
	}

	private Task ShowUnlockQuestion(Action confirmed)
	{
		Button button = ChoiceCard(Icons.Unlock, "Unlock everything", LauncherEnvironment.IsNative ? "Adds it all to your own save. Your progress stays." : "Switch to a completed save.");
		button.Click += (object? _, RoutedEventArgs _) =>
		{
			confirmed();
			CloseDialog();
		};
		StackPanel stackPanel = new StackPanel
		{
			Spacing = 10.0,
			MaxWidth = 540.0
		};
		stackPanel.Children.Add(new TextBlock
		{
			Text = LauncherEnvironment.IsNative ? "A copy of your save as it is now goes to user/backups, so you can go back to it later." : "Your current save is kept as assets\\DB_SAVE.backup_<date>, so you can go back to it later.",
			FontSize = 14.0,
			TextWrapping = TextWrapping.Wrap
		});
		stackPanel.Children.Add(button);
		return ShowDialog("Unlock everything", stackPanel, button);
	}

	private Task ShowNewSaveQuestion(Action<string> chosen)
	{
		Button button = ChoiceCard(Icons.Play, "New game", "Start from zero and unlock everything as you play.");
		Button button2 = ChoiceCard(Icons.Save, "Everything unlocked", LauncherEnvironment.IsNative ? "Start with all characters, attacks and stages." : "Start with a completed save.");
		button.Click += (object? _, RoutedEventArgs _) =>
		{
			chosen("new");
			CloseDialog();
		};
		button2.Click += (object? _, RoutedEventArgs _) =>
		{
			chosen("completed");
			CloseDialog();
		};
		StackPanel stackPanel = new StackPanel
		{
			Spacing = 10.0,
			MaxWidth = 540.0
		};
		stackPanel.Children.Add(new TextBlock
		{
			Text = "There is no save yet. How do you want to start?",
			FontSize = 14.0,
			TextWrapping = TextWrapping.Wrap
		});
		stackPanel.Children.Add(button);
		stackPanel.Children.Add(button2);
		stackPanel.Children.Add(new TextBlock
		{
			Text = LauncherEnvironment.IsNative ? "You can also unlock everything later, with Unlock All." : "To start over later, close the game and move assets\\DB_SAVE out of the game folder: PLAY asks again.",
			FontSize = 12.0,
			Opacity = 0.58,
			TextWrapping = TextWrapping.Wrap
		});
		return ShowDialog("New save", stackPanel, button, button2);
	}

	private static Button ChoiceCard(Geometry mark, string title, string subtitle)
	{
		StackPanel stackPanel = new StackPanel
		{
			Spacing = 2.0,
			VerticalAlignment = VerticalAlignment.Center
		};
		stackPanel.Children.Add(new TextBlock
		{
			Text = title,
			FontSize = 15.0,
			FontWeight = FontWeight.DemiBold
		});
		stackPanel.Children.Add(new TextBlock
		{
			Text = subtitle,
			Opacity = 0.62,
			FontSize = 12.0,
			TextWrapping = TextWrapping.Wrap
		});
		StackPanel stackPanel2 = new StackPanel
		{
			Orientation = Orientation.Horizontal,
			Spacing = 12.0
		};
		stackPanel2.Children.Add(IconPath(mark, 22.0, AccentHotBrush));
		stackPanel2.Children.Add(stackPanel);
		Button button = new Button
		{
			Content = stackPanel2,
			HorizontalAlignment = HorizontalAlignment.Stretch,
			HorizontalContentAlignment = HorizontalAlignment.Left,
			Padding = new Thickness(14.0, 12.0, 14.0, 12.0),
			Background = new SolidColorBrush(Color.FromArgb(byte.MaxValue, 20, 16, 21)),
			BorderBrush = new SolidColorBrush(App.PanelBorder),
			BorderThickness = new Thickness(0.65),
			CornerRadius = new CornerRadius(10.0)
		};
		AttachSmoothHover(button, 1.012);
		return button;
	}
}
