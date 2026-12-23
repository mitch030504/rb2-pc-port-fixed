using System;
using System.Collections.Generic;
using System.ComponentModel;
using System.Diagnostics;
using System.IO;
using System.Linq;
using System.Net.Http;
using System.Runtime.InteropServices;
using System.Text.Json;
using System.Threading;
using System.Threading.Tasks;
using Avalonia;
using Avalonia.Controls;
using Avalonia.Controls.Documents;
using Avalonia.Controls.Shapes;
using Avalonia.Input;
using Avalonia.Interactivity;
using Avalonia.Layout;
using Avalonia.LogicalTree;
using Avalonia.Media;
using Avalonia.Media.Imaging;
using Avalonia.Platform;
using Avalonia.Platform.Storage;
using Avalonia.Threading;
using Avalonia.VisualTree;
using RB2ModCore;

namespace RB2ModManager;

public sealed class MainWindow : Window
{
	private readonly GameBananaClient banana = new GameBananaClient();

	private Control browsePage;

	private Button browseTab;

	private readonly StackPanel browseList = new StackPanel();

	private readonly Border browseDetail = new Border();

	private readonly TextBox browseSearch = new TextBox();

	private readonly ComboBox browseCategory = new ComboBox();

	private readonly ComboBox browseSort = new ComboBox();

	private readonly CheckBox browseOther = new CheckBox();

	private readonly TextBlock browseCount = new TextBlock();

	private readonly List<GbMod> browseMods = new List<GbMod>();

	private readonly Dictionary<int, List<GbFile>> browseFiles = new Dictionary<int, List<GbFile>>();

	private readonly Dictionary<int, List<string>> browseRb2 = new Dictionary<int, List<string>>();

	private readonly HashSet<int> browseReplace = new HashSet<int>();

	private readonly Dictionary<string, Bitmap?> webImages = new Dictionary<string, Bitmap>(StringComparer.Ordinal);

	private List<GbCategory> categories = new List<GbCategory>();

	private GbMod? browseSelected;

	private GbProfile? browseProfile;

	private int browsePageNumber;

	private bool browseComplete = true;

	private bool browseLoaded;

	private string? browseError;

	private bool browseLoading;

	private CancellationTokenSource? browseCancel;

	private readonly Dictionary<int, int> browseImageIndex = new Dictionary<int, int>();

	private readonly Dictionary<int, List<string>> inside = new Dictionary<int, List<string>>();

	private readonly HashSet<int> insideAsked = new HashSet<int>();

	private readonly StackPanel idRows = new StackPanel();

	private readonly TextBlock idSummary = new TextBlock
	{
		FontSize = 14.0,
		VerticalAlignment = VerticalAlignment.Center
	};

	private Button organizeButton;

	private static readonly IBrush AccentBrush = new SolidColorBrush(App.Accent);

	private static readonly IBrush AccentHotBrush = new SolidColorBrush(App.AccentHot);

	private static readonly IBrush PanelBrush = new SolidColorBrush(App.Panel);

	private static readonly IBrush PanelBorderBrush = new SolidColorBrush(App.PanelBorder);

	private static readonly IBrush SuccessBrush = new SolidColorBrush(Color.FromArgb(byte.MaxValue, 126, 224, 129));

	private static readonly IBrush WarningBrush = new SolidColorBrush(Color.FromArgb(byte.MaxValue, byte.MaxValue, 196, 92));

	private static readonly IBrush ErrorBrush = new SolidColorBrush(Color.FromArgb(byte.MaxValue, byte.MaxValue, 104, 88));

	private static readonly IBrush MutedBrush = new SolidColorBrush(Color.FromArgb(150, byte.MaxValue, byte.MaxValue, byte.MaxValue));

	private static readonly IBrush ChipBrush = new SolidColorBrush(Color.FromArgb(150, 44, 26, 31));

	private static readonly FontFamily InterFont = new FontFamily("fonts:Inter#Inter");

	private readonly bool preview;

	private GameInstall? game;

	private ModLibrary? library;

	private List<CharacterSlot> map = new List<CharacterSlot>();

	private InstalledMod? selected;

	private string page = "installed";

	private bool gameRunning;

	private bool rebuilding;

	private readonly Dictionary<string, Bitmap?> previews = new Dictionary<string, Bitmap>(StringComparer.OrdinalIgnoreCase);

	private readonly StackPanel modList = new StackPanel();

	private readonly TextBox search = new TextBox();

	private readonly TextBlock modCount = new TextBlock();

	private readonly Dictionary<string, IImage?> faces = new Dictionary<string, IImage>(StringComparer.OrdinalIgnoreCase);

	private readonly Border detailHost = new Border();

	private static readonly string[] SortChoices = new string[5] { "ID", "Name", "Enabled first", "Disabled first", "Author" };

	private readonly ComboBox sortBox = new ComboBox();

	private readonly TextBlock statusText = new TextBlock
	{
		FontSize = 12.0,
		Opacity = 0.72,
		TextWrapping = TextWrapping.Wrap
	};

	private readonly TextBlock gameText = new TextBlock
	{
		FontSize = 12.0,
		Opacity = 0.5,
		TextTrimming = TextTrimming.CharacterEllipsis
	};

	private readonly Border runningBanner = new Border();

	private readonly Grid overlay = new Grid
	{
		IsVisible = false
	};

	private readonly Panel pageHost = new Panel();

	private Control installedPage;

	private Control idsPage;

	private Control noGamePage;

	private Button installedTab;

	private Button idsTab;

	private Button addButton;

	private Button playButton;

	private TaskCompletionSource<bool>? dialogResult;

	private readonly CancellationTokenSource closing = new CancellationTokenSource();

	private Dictionary<string, List<(ReplaceMod Other, List<string> Keys)>> replaceClashes = new Dictionary<string, List<(ReplaceMod, List<string>)>>(StringComparer.OrdinalIgnoreCase);

	private List<ModUpdate> updates = new List<ModUpdate>();

	private bool checkingUpdates;

	private Button updatesButton;

	private int PendingUpdates => updates.Select((ModUpdate u) => (ModId: u.Installed.ModId, Id: u.File.Id)).Distinct().Count();

	private Control BuildBrowsePage()
	{
		Grid grid = new Grid();
		grid.ColumnDefinitions.Add(new ColumnDefinition(GridLength.Star));
		grid.ColumnDefinitions.Add(new ColumnDefinition(new GridLength(400.0)));
		Grid grid2 = new Grid();
		grid2.RowDefinitions.Add(new RowDefinition(GridLength.Auto));
		grid2.RowDefinitions.Add(new RowDefinition(GridLength.Star));
		Grid grid3 = new Grid
		{
			Margin = new Thickness(0.0, 0.0, 0.0, 6.0)
		};
		grid3.ColumnDefinitions.Add(new ColumnDefinition(GridLength.Star));
		grid3.ColumnDefinitions.Add(new ColumnDefinition(GridLength.Auto));
		grid3.ColumnDefinitions.Add(new ColumnDefinition(GridLength.Auto));
		browseSearch.Watermark = "Search GameBanana…";
		browseSearch.Height = 36.0;
		browseSearch.VerticalAlignment = VerticalAlignment.Top;
		browseSearch.FontSize = 14.0;
		browseSearch.VerticalContentAlignment = VerticalAlignment.Center;
		browseSearch.KeyDown += (object? _, KeyEventArgs e) =>
		{
			if (e.Key == Key.Return)
			{
				e.Handled = true;
				_ = LoadBrowse(reset: true);
			}
		};
		grid3.Children.Add(browseSearch);
		browseCategory.ItemsSource = new string[1] { "All categories" };
		browseCategory.SelectedIndex = 0;
		browseCategory.Height = 36.0;
		browseCategory.VerticalAlignment = VerticalAlignment.Top;
		browseCategory.MinWidth = 150.0;
		browseCategory.Margin = new Thickness(8.0, 0.0, 0.0, 0.0);
		browseCategory.SelectionChanged += (object? _, SelectionChangedEventArgs _) =>
		{
			if (browseLoaded)
			{
				LoadBrowse(reset: true);
			}
		};
		Grid.SetColumn(browseCategory, 1);
		grid3.Children.Add(browseCategory);
		browseSort.ItemsSource = GameBananaClient.Sorts.Select(((string Key, string Label) s) => s.Label).ToList();
		browseSort.SelectedIndex = 0;
		browseSort.Height = 36.0;
		browseSort.VerticalAlignment = VerticalAlignment.Top;
		browseSort.MinWidth = 160.0;
		browseSort.Margin = new Thickness(8.0, 0.0, 0.0, 0.0);
		browseSort.SelectionChanged += (object? _, SelectionChangedEventArgs _) =>
		{
			if (browseLoaded)
			{
				LoadBrowse(reset: true);
			}
		};
		Grid.SetColumn(browseSort, 2);
		grid3.Children.Add(browseSort);
		Grid grid4 = new Grid();
		grid4.ColumnDefinitions.Add(new ColumnDefinition(GridLength.Star));
		grid4.ColumnDefinitions.Add(new ColumnDefinition(GridLength.Auto));
		browseCount.FontSize = 13.0;
		browseCount.Opacity = 0.7;
		browseCount.VerticalAlignment = VerticalAlignment.Center;
		grid4.Children.Add(browseCount);
		browseOther.Content = "Show mods the Mod Manager can't install";
		browseOther.FontSize = 13.0;
		ToolTip.SetTip(browseOther, "Mods with no .rb2mod and no model file the game loads from a mod folder (sound packs, old PS3 dumps).");
		browseOther.IsCheckedChanged += (object? _, RoutedEventArgs _) =>
		{
			RebuildBrowseList();
		};
		Grid.SetColumn(browseOther, 1);
		grid4.Children.Add(browseOther);
		StackPanel stackPanel = new StackPanel();
		stackPanel.Children.Add(grid3);
		stackPanel.Children.Add(grid4);
		stackPanel.Margin = new Thickness(0.0, 0.0, 0.0, 8.0);
		grid2.Children.Add(stackPanel);
		Border border = new Border
		{
			Background = PanelBrush,
			BorderBrush = PanelBorderBrush,
			BorderThickness = new Thickness(0.65),
			CornerRadius = new CornerRadius(10.0),
			ClipToBounds = true,
			Child = new ScrollViewer
			{
				Content = browseList
			}
		};
		Grid.SetRow(border, 1);
		grid2.Children.Add(border);
		grid.Children.Add(grid2);
		browseDetail.Margin = new Thickness(14.0, 0.0, 0.0, 0.0);
		Grid.SetColumn(browseDetail, 1);
		grid.Children.Add(browseDetail);
		return grid;
	}

	private void BrowseShown()
	{
		if (!browseLoaded && !browseLoading)
		{
			LoadBrowse(reset: true);
		}
	}

	private async Task LoadBrowse(bool reset)
	{
		browseCancel?.Cancel();
		CancellationTokenSource cancel = new CancellationTokenSource();
		browseCancel = cancel;
		browseLoading = true;
		browseError = null;
		if (reset)
		{
			browseMods.Clear();
			browsePageNumber = 0;
			browseComplete = true;
		}
		RebuildBrowseList();
		try
		{
			if (categories.Count == 0)
			{
				categories = await banana.Categories(cancel.Token);
				browseLoaded = false;
				int selectedIndex = browseCategory.SelectedIndex;
				browseCategory.ItemsSource = new string[1] { "All categories" }.Concat(categories.Select((GbCategory c) => $"{c.Name} ({c.Count})")).ToList();
				browseCategory.SelectedIndex = Math.Max(0, selectedIndex);
			}
			string item = GameBananaClient.Sorts[Math.Max(0, browseSort.SelectedIndex)].Key;
			int? category = ((browseCategory.SelectedIndex > 0 && browseCategory.SelectedIndex - 1 < categories.Count) ? new int?(categories[browseCategory.SelectedIndex - 1].Id) : ((int?)null));
			string search = browseSearch.Text?.Trim();
			GbPage gbPage = await banana.Browse(browsePageNumber + 1, item, category, search, cancel.Token);
			if (cancel.IsCancellationRequested)
			{
				return;
			}
			browsePageNumber++;
			List<GbMod> mods = ((!category.HasValue || string.IsNullOrEmpty(search)) ? gbPage.Mods : gbPage.Mods.Where((GbMod m) => m.Category == categories[browseCategory.SelectedIndex - 1].Name).ToList());
			browseMods.AddRange(mods.Where((GbMod m) => browseMods.All((GbMod o) => o.Id != m.Id)));
			browseComplete = gbPage.Complete || gbPage.Mods.Count == 0;
			browseCount.Text = (string.IsNullOrEmpty(search) ? $"{gbPage.Total} mods on GameBanana" : $"{gbPage.Total} found for \"{search}\"");
			browseLoaded = true;
			browseLoading = false;
			if ((object)browseSelected == null)
			{
				browseSelected = browseMods.FirstOrDefault();
			}
			RebuildBrowseList();
			int key;
			if ((object)browseSelected != null)
			{
				int? num = browseProfile?.Mod.Id;
				key = browseSelected.Id;
				if (num != key)
				{
					SelectBrowse(browseSelected);
				}
			}
			foreach (KeyValuePair<int, List<GbFile>> item2 in await banana.Files(mods.Select((GbMod m) => m.Id), cancel.Token))
			{
				item2.Deconstruct(out key, out var value);
				int key2 = key;
				List<GbFile> value2 = value;
				browseFiles[key2] = value2;
			}
			SemaphoreSlim gate = new SemaphoreSlim(4);
			try
			{
				await Task.WhenAll(((IEnumerable<GbMod>)mods).Select((Func<GbMod, Task>)(async (GbMod mod) =>
				{
					await gate.WaitAsync(cancel.Token);
					try
					{
						List<string> found = new List<string>();
						bool replace = false;
						foreach (GbFile file in browseFiles.GetValueOrDefault(mod.Id) ?? new List<GbFile>())
						{
							try
							{
								List<string> list = found;
								list.AddRange(await banana.Rb2ModsIn(file, cancel.Token));
								bool flag = file.IsArchive;
								if (flag)
								{
									flag = ReplaceMods.HasAssets(await banana.ArchiveContents(file.Id, cancel.Token));
								}
								if (flag)
								{
									replace = true;
								}
							}
							catch (HttpRequestException)
							{
							}
						}
						await Dispatcher.UIThread.InvokeAsync(() =>
						{
							browseRb2[mod.Id] = found;
							if (replace)
							{
								browseReplace.Add(mod.Id);
							}
							RebuildBrowseList();
						});
					}
					finally
					{
						gate.Release();
					}
				})));
			}
			finally
			{
				if (gate != null)
				{
					((IDisposable)gate).Dispose();
				}
			}
		}
		catch (OperationCanceledException) when (cancel.IsCancellationRequested)
		{
		}
		catch (Exception ex2) when ((ex2 is HttpRequestException || ex2 is TaskCanceledException || ex2 is InvalidDataException || ex2 is JsonException) ? true : false)
		{
			browseError = ((ex2 is TaskCanceledException) ? "GameBanana took too long to answer." : ex2.Message);
		}
		finally
		{
			if (browseCancel == cancel)
			{
				browseLoading = false;
				RebuildBrowseList();
			}
		}
	}

	private HashSet<int> InstalledFromBanana()
	{
		if (game == null || library == null)
		{
			return new HashSet<int>();
		}
		HashSet<string> files = (from m in library.Mods
			where m.Source == ModSource.Package
			select System.IO.Path.GetFileName(m.Path)).ToHashSet(StringComparer.OrdinalIgnoreCase);
		HashSet<string> folders = (from m in library.Mods
			where m.Source == ModSource.Replace
			select m.Name).ToHashSet(StringComparer.OrdinalIgnoreCase);
		return (from s in ModDownloads.Sources(game)
			where (!(s.Kind == "replace")) ? files.Contains(s.File) : folders.Contains(s.File)
			select s.ModId).ToHashSet();
	}

	private void RebuildBrowseList()
	{
		browseList.Children.Clear();
		HashSet<int> hashSet = InstalledFromBanana();
		bool showOther = browseOther.IsChecked == true;
		List<GbMod> list = browseMods.Where((GbMod m) => showOther || !browseRb2.TryGetValue(m.Id, out List<string> value) || value.Count > 0 || browseReplace.Contains(m.Id)).ToList();
		int num = 0;
		foreach (GbMod item in list)
		{
			browseList.Children.Add(BrowseRow(item, num++, hashSet.Contains(item.Id)));
		}
		int num2 = browseMods.Count - list.Count;
		StackPanel stackPanel = new StackPanel
		{
			Spacing = 10.0,
			Margin = new Thickness(18.0, 18.0),
			HorizontalAlignment = HorizontalAlignment.Center
		};
		if (browseError != null)
		{
			stackPanel.Children.Add(new StackPanel
			{
				Orientation = Orientation.Horizontal,
				Spacing = 8.0,
				HorizontalAlignment = HorizontalAlignment.Center,
				Children = 
				{
					(Control)IconPath(Icons.Warning, 16.0, WarningBrush),
					(Control)Text("Couldn't reach GameBanana: " + browseError, 13.0, WarningBrush)
				}
			});
			Button button = SmallButton("Try again", Icons.Sync, (object? _, RoutedEventArgs _) =>
			{
				LoadBrowse(browseMods.Count == 0);
			});
			button.HorizontalAlignment = HorizontalAlignment.Center;
			stackPanel.Children.Add(button);
		}
		else if (browseLoading)
		{
			stackPanel.Children.Add(new StackPanel
			{
				Spacing = 8.0,
				Width = 260.0,
				Children = 
				{
					(Control)Text("Reading GameBanana…", 13.0, MutedBrush),
					(Control)new ProgressBar
					{
						IsIndeterminate = true,
						Height = 4.0,
						Foreground = AccentBrush,
						Background = new SolidColorBrush(Color.FromArgb(50, byte.MaxValue, byte.MaxValue, byte.MaxValue))
					}
				}
			});
		}
		else if (list.Count == 0 && browseLoaded)
		{
			stackPanel.Children.Add(IconPath(Icons.Puzzle, 34.0, AccentHotBrush));
			stackPanel.Children.Add(new TextBlock
			{
				Text = "No mod for the Mod Manager here yet",
				FontSize = 17.0,
				FontWeight = FontWeight.DemiBold,
				HorizontalAlignment = HorizontalAlignment.Center
			});
			stackPanel.Children.Add(new TextBlock
			{
				Text = ((num2 > 0) ? $"{num2} mod{((num2 == 1) ? "" : "s")} the Mod Manager can't install: tick \"Show mods the Mod Manager can't install\" to see them." : "Mods posted as .rb2mod or as model files (inside a .zip, .7z or .rar) show here."),
				Opacity = 0.65,
				TextWrapping = TextWrapping.Wrap,
				TextAlignment = TextAlignment.Center,
				MaxWidth = 460.0
			});
		}
		if (!browseLoading && browseError == null && !browseComplete && browseMods.Count > 0)
		{
			Button button2 = SmallButton("Load more", Icons.Download, (object? _, RoutedEventArgs _) =>
			{
				LoadBrowse(reset: false);
			});
			button2.HorizontalAlignment = HorizontalAlignment.Center;
			stackPanel.Children.Add(button2);
		}
		if (stackPanel.Children.Count > 0)
		{
			browseList.Children.Add(stackPanel);
		}
		browseDetail.Child = (((object)browseSelected == null) ? null : BrowseDetail(browseSelected, hashSet.Contains(browseSelected.Id)));
	}

	private Control BrowseRow(GbMod mod, int index, bool installed)
	{
		Grid grid = new Grid
		{
			MinHeight = 66.0
		};
		grid.ColumnDefinitions.Add(new ColumnDefinition(new GridLength(126.0)));
		grid.ColumnDefinitions.Add(new ColumnDefinition(GridLength.Star));
		grid.ColumnDefinitions.Add(new ColumnDefinition(GridLength.Auto));
		Border border = new Border
		{
			Width = 100.0,
			Height = 56.0,
			CornerRadius = new CornerRadius(6.0),
			ClipToBounds = true,
			Background = PictureBackground(),
			Margin = new Thickness(14.0, 0.0, 12.0, 0.0)
		};
		GbImage gbImage = mod.Images.FirstOrDefault();
		if ((object)gbImage != null)
		{
			border.Child = WebImage(gbImage.Small, 200, Stretch.UniformToFill);
		}
		grid.Children.Add(border);
		bool flag = browseRb2.TryGetValue(mod.Id, out List<string> value) && value.Count == 0 && !browseReplace.Contains(mod.Id);
		StackPanel stackPanel = new StackPanel
		{
			Spacing = 2.0,
			VerticalAlignment = VerticalAlignment.Center,
			Opacity = (flag ? 0.55 : 1.0)
		};
		StackPanel stackPanel2 = new StackPanel
		{
			Orientation = Orientation.Horizontal,
			Spacing = 8.0
		};
		stackPanel2.Children.Add(new TextBlock
		{
			Text = mod.Name,
			FontSize = 14.0,
			FontWeight = FontWeight.DemiBold,
			TextTrimming = TextTrimming.CharacterEllipsis,
			VerticalAlignment = VerticalAlignment.Center
		});
		if (installed)
		{
			stackPanel2.Children.Add(Badge("Installed", SuccessBrush));
		}
		else if (value == null)
		{
			stackPanel2.Children.Add(Badge("Checking…", MutedBrush));
		}
		else if (value.Count > 0)
		{
			stackPanel2.Children.Add(Badge("Ready to install", AccentHotBrush));
		}
		else if (browseReplace.Contains(mod.Id))
		{
			stackPanel2.Children.Add(Badge("Replacement", WarningBrush));
		}
		else
		{
			stackPanel2.Children.Add(Badge("Other setup", MutedBrush));
		}
		stackPanel.Children.Add(stackPanel2);
		stackPanel.Children.Add(new TextBlock
		{
			Text = $"by {mod.Submitter}  ·  {mod.Category}  ·  updated {Ago(mod.Modified)}",
			FontSize = 12.0,
			Foreground = MutedBrush,
			TextTrimming = TextTrimming.CharacterEllipsis
		});
		Grid.SetColumn(stackPanel, 1);
		grid.Children.Add(stackPanel);
		TextBlock textBlock = Text($"♥ {mod.Likes}    {Compact(mod.Views)} views", 12.0, MutedBrush);
		textBlock.Margin = new Thickness(8.0, 0.0, 16.0, 0.0);
		Grid.SetColumn(textBlock, 2);
		grid.Children.Add(textBlock);
		bool flag2 = mod.Id == browseSelected?.Id;
		Border border2 = new Border
		{
			Child = grid,
			Padding = new Thickness(0.0, 5.0)
		};
		IBrush background;
		if (!flag2)
		{
			background = RowBrush(index);
		}
		else
		{
			IBrush brush = new SolidColorBrush(Color.FromArgb(100, 241, 84, 50));
			background = brush;
		}
		border2.Background = background;
		IBrush borderBrush;
		if (!flag2)
		{
			IBrush brush = Brushes.Transparent;
			borderBrush = brush;
		}
		else
		{
			borderBrush = AccentHotBrush;
		}
		border2.BorderBrush = borderBrush;
		border2.BorderThickness = new Thickness(3.0, 0.0, 0.0, 0.0);
		border2.Cursor = new Cursor(StandardCursorType.Hand);
		Border host = border2;
		if (!flag2)
		{
			IBrush rest = host.Background;
			host.PointerEntered += (object? _, PointerEventArgs _) =>
			{
				host.Background = new SolidColorBrush(Color.FromArgb(70, byte.MaxValue, 129, 90));
			};
			host.PointerExited += (object? _, PointerEventArgs _) =>
			{
				host.Background = rest;
			};
		}
		host.PointerPressed += (object? _, PointerPressedEventArgs _) =>
		{
			SelectBrowse(mod);
		};
		return host;
	}

	private async Task SelectBrowse(GbMod mod)
	{
		browseSelected = mod;
		browseProfile = null;
		RebuildBrowseList();
		try
		{
			GbProfile gbProfile = await banana.Profile(mod.Id);
			if (browseSelected?.Id != mod.Id)
			{
				return;
			}
			browseProfile = gbProfile;
			browseFiles[mod.Id] = gbProfile.Files;
		}
		catch (Exception ex) when ((ex is HttpRequestException || ex is TaskCanceledException || ex is InvalidDataException || ex is JsonException) ? true : false)
		{
			SetStatus("Couldn't read " + mod.Name + " on GameBanana: " + ex.Message, WarningBrush);
		}
		RebuildBrowseList();
	}

	private Control BrowseDetail(GbMod mod, bool installed)
	{
		StackPanel stackPanel = new StackPanel
		{
			Spacing = 10.0
		};
		Border border = new Border
		{
			Height = 205.0,
			CornerRadius = new CornerRadius(8.0),
			ClipToBounds = true,
			Background = PictureBackground()
		};
		IReadOnlyList<GbImage> images = mod.Images;
		int num = Math.Clamp(browseImageIndex.GetValueOrDefault(mod.Id), 0, Math.Max(0, images.Count - 1));
		if (images.Count > 0)
		{
			border.Child = WebImage(images[num].Medium, 0, Stretch.Uniform);
		}
		stackPanel.Children.Add(border);
		if (images.Count > 1)
		{
			StackPanel stackPanel2 = new StackPanel
			{
				Orientation = Orientation.Horizontal,
				Spacing = 6.0
			};
			for (int i = 0; i < images.Count && i < 8; i++)
			{
				int at = i;
				Border border2 = new Border
				{
					Width = 40.0,
					Height = 24.0,
					CornerRadius = new CornerRadius(4.0),
					ClipToBounds = true,
					Background = PictureBackground()
				};
				IBrush borderBrush;
				if (i != num)
				{
					IBrush transparent = Brushes.Transparent;
					borderBrush = transparent;
				}
				else
				{
					borderBrush = AccentHotBrush;
				}
				border2.BorderBrush = borderBrush;
				border2.BorderThickness = new Thickness(1.2);
				border2.Child = WebImage(images[i].Small, 80, Stretch.UniformToFill);
				border2.Cursor = new Cursor(StandardCursorType.Hand);
				Border border3 = border2;
				border3.PointerPressed += (object? _, PointerPressedEventArgs _) =>
				{
					browseImageIndex[mod.Id] = at;
					RebuildBrowseList();
				};
				stackPanel2.Children.Add(border3);
			}
			stackPanel.Children.Add(stackPanel2);
		}
		stackPanel.Children.Add(new TextBlock
		{
			Text = mod.Name,
			FontSize = 19.0,
			FontWeight = FontWeight.DemiBold,
			TextWrapping = TextWrapping.Wrap
		});
		List<string> list = new List<string>
		{
			"by " + mod.Submitter,
			mod.Category
		};
		if (mod.Version.Length > 0)
		{
			list.Add("version " + mod.Version);
		}
		if (browseProfile?.Mod.Id == mod.Id)
		{
			list.Add(Compact(browseProfile.Downloads) + " downloads");
		}
		stackPanel.Children.Add(Text(string.Join("  ·  ", list), 12.5, MutedBrush));
		if (installed)
		{
			stackPanel.Children.Add(new StackPanel
			{
				Orientation = Orientation.Horizontal,
				Spacing = 6.0,
				Children = 
				{
					(Control)IconPath(Icons.Check, 14.0, SuccessBrush),
					(Control)Text("Installed", 13.0, SuccessBrush)
				}
			});
		}
		stackPanel.Children.Add(new TextBlock
		{
			Text = "FILES",
			FontSize = 11.0,
			LetterSpacing = 1.5,
			FontWeight = FontWeight.DemiBold,
			Foreground = AccentHotBrush,
			Margin = new Thickness(0.0, 4.0, 0.0, 0.0)
		});
		List<GbFile> valueOrDefault = browseFiles.GetValueOrDefault(mod.Id);
		if (valueOrDefault == null)
		{
			stackPanel.Children.Add(Text("Reading…", 12.0, MutedBrush));
		}
		else if (valueOrDefault.Count == 0)
		{
			stackPanel.Children.Add(Text("No files.", 12.0, MutedBrush));
		}
		else
		{
			foreach (GbFile item in valueOrDefault.OrderByDescending((GbFile f) => f.Added))
			{
				stackPanel.Children.Add(FileCard(mod, item));
			}
		}
		if (browseProfile?.Mod.Id == mod.Id && browseProfile.Text.Length > 0)
		{
			stackPanel.Children.Add(new TextBlock
			{
				Text = "ABOUT",
				FontSize = 11.0,
				LetterSpacing = 1.5,
				FontWeight = FontWeight.DemiBold,
				Foreground = AccentHotBrush,
				Margin = new Thickness(0.0, 4.0, 0.0, 0.0)
			});
			string text = ((browseProfile.Text.Length > 2400) ? (browseProfile.Text.Substring(0, 2400) + "…") : browseProfile.Text);
			stackPanel.Children.Add(new TextBlock
			{
				Text = text,
				FontSize = 12.5,
				Opacity = 0.82,
				TextWrapping = TextWrapping.Wrap
			});
		}
		Button button = SmallButton("Open on GameBanana", Icons.Info, (object? _, RoutedEventArgs _) =>
		{
			OpenUrl(mod.Url);
		});
		button.Margin = new Thickness(0.0, 4.0, 0.0, 0.0);
		stackPanel.Children.Add(button);
		return new Border
		{
			Background = PanelBrush,
			BorderBrush = PanelBorderBrush,
			BorderThickness = new Thickness(0.65),
			CornerRadius = new CornerRadius(12.0),
			Child = new ScrollViewer
			{
				Content = new Border
				{
					Padding = new Thickness(14.0),
					Child = stackPanel
				}
			}
		};
	}

	private Control FileCard(GbMod mod, GbFile file)
	{
		Grid grid = new Grid();
		grid.ColumnDefinitions.Add(new ColumnDefinition(GridLength.Star));
		grid.ColumnDefinitions.Add(new ColumnDefinition(GridLength.Auto));
		StackPanel stackPanel = new StackPanel
		{
			Spacing = 2.0
		};
		stackPanel.Children.Add(new TextBlock
		{
			Text = file.Name,
			FontSize = 13.0,
			FontWeight = FontWeight.DemiBold,
			TextTrimming = TextTrimming.CharacterEllipsis
		});
		stackPanel.Children.Add(Text($"{Size(file.Size)}  ·  {file.Added.LocalDateTime:yyyy-MM-dd}{((file.Version.Length > 0) ? ("  ·  v" + file.Version) : "")}", 11.5, MutedBrush));
		bool flag = false;
		if (!file.Clean)
		{
			stackPanel.Children.Add(Text("GameBanana's virus check flagged this file.", 11.5, ErrorBrush));
		}
		else if (file.IsRb2Mod)
		{
			flag = true;
			stackPanel.Children.Add(Text("A .rb2mod", 11.5, SuccessBrush));
		}
		else if (file.IsArchive)
		{
			List<string> list = InsideCache(file);
			List<string> list2 = ((list != null) ? (from f in list
				where f.EndsWith(".rb2mod", StringComparison.OrdinalIgnoreCase)
				select f.Split('/')[^1]).ToList() : null);
			if (list == null)
			{
				stackPanel.Children.Add(Text("Checking what's inside…", 11.5, MutedBrush));
				CheckInside(file);
			}
			else if (list2.Count > 0)
			{
				flag = true;
				stackPanel.Children.Add(Text("Has " + string.Join(", ", list2), 11.5, SuccessBrush));
			}
			else if (ReplaceMods.HasAssets(list))
			{
				flag = true;
				stackPanel.Children.Add(Text("Replacement mod: takes the place of game models, in its own folder (the game's files stay as they are).", 11.5, WarningBrush));
			}
			else if (list.Any(ReplaceMods.IsRawPs3))
			{
				stackPanel.Children.Add(Text("Old PS3 files (.spr / .ioram / .vram): the PC port can't load them.", 11.5, MutedBrush));
			}
			else
			{
				stackPanel.Children.Add(Text("Nothing the Mod Manager can install.", 11.5, MutedBrush));
			}
		}
		else
		{
			stackPanel.Children.Add(Text("Not a .rb2mod.", 11.5, MutedBrush));
		}
		if (file.Description.Length > 0)
		{
			stackPanel.Children.Add(new TextBlock
			{
				Text = file.Description,
				FontSize = 11.5,
				Opacity = 0.7,
				TextWrapping = TextWrapping.Wrap
			});
		}
		grid.Children.Add(stackPanel);
		if (flag)
		{
			Button button = DialogButton("Install", Icons.Download, primary: true);
			button.MinWidth = 100.0;
			button.Height = 32.0;
			button.VerticalAlignment = VerticalAlignment.Center;
			button.IsEnabled = !gameRunning;
			button.Margin = new Thickness(8.0, 0.0, 0.0, 0.0);
			button.Click += (object? _, RoutedEventArgs _) =>
			{
				InstallFromBanana(mod, file);
			};
			Grid.SetColumn(button, 1);
			grid.Children.Add(button);
		}
		return new Border
		{
			Child = grid,
			Padding = new Thickness(10.0, 8.0),
			CornerRadius = new CornerRadius(8.0),
			Background = new SolidColorBrush(Color.FromArgb(120, 0, 0, 0))
		};
	}

	private List<string>? InsideCache(GbFile file)
	{
		return inside.GetValueOrDefault(file.Id);
	}

	private async Task CheckInside(GbFile file)
	{
		if (insideAsked.Add(file.Id))
		{
			try
			{
				Dictionary<int, List<string>> dictionary = inside;
				int id = file.Id;
				dictionary[id] = (await banana.ArchiveContents(file.Id)).ToList();
			}
			catch (HttpRequestException)
			{
				inside[file.Id] = new List<string>();
			}
			RebuildBrowseList();
		}
	}

	private async Task<int> InstallFromBanana(GbMod mod, GbFile file, IReadOnlyCollection<InstalledMod>? replacing = null, bool ask = true)
	{
		if (game == null)
		{
			SetStatus("Choose the game folder first.", WarningBrush);
			return 0;
		}
		if (game.GameRunning())
		{
			await ShowMessage("Close the game first", "The game is using the mods: close it, then install.");
			return 0;
		}
		string download = await DownloadWithProgress(file);
		if (download == null)
		{
			return 0;
		}
		int num2;
		try
		{
			int num = ((!file.IsRb2Mod) ? (await InstallArchive(download, ReplaceMods.FolderName(mod.Name), (mod, file), null, replacing, ask)) : (await InstallFiles(new _003C_003Ez__ReadOnlySingleElementList<string>(download), (mod, file), replacing, ask)));
			num2 = num;
		}
		finally
		{
			try
			{
				File.Delete(download);
			}
			catch (Exception ex) when ((ex is IOException || ex is UnauthorizedAccessException) ? true : false)
			{
			}
		}
		RebuildBrowseList();
		if (num2 > 0)
		{
			SetStatus(mod.Name + " installed from GameBanana.", SuccessBrush);
		}
		return num2;
	}

	private async Task<string?> DownloadWithProgress(GbFile file)
	{
		if (game == null)
		{
			return null;
		}
		CancellationTokenSource cancel = new CancellationTokenSource();
		TextBlock item = new TextBlock
		{
			Text = "Downloading " + file.Name + "…",
			FontSize = 15.0,
			FontWeight = FontWeight.DemiBold,
			TextTrimming = TextTrimming.CharacterEllipsis
		};
		ProgressBar bar = new ProgressBar
		{
			Minimum = 0.0,
			Maximum = 1.0,
			Height = 6.0,
			Foreground = AccentBrush,
			Background = new SolidColorBrush(Color.FromArgb(50, byte.MaxValue, byte.MaxValue, byte.MaxValue))
		};
		TextBlock detail = Text(Size(file.Size), 12.0, MutedBrush);
		Button button = DialogButton("Cancel", null, primary: false);
		button.HorizontalAlignment = HorizontalAlignment.Right;
		button.Click += (object? _, RoutedEventArgs _) =>
		{
			cancel.Cancel();
		};
		overlay.Children.Clear();
		overlay.Children.Add(new Border
		{
			HorizontalAlignment = HorizontalAlignment.Center,
			VerticalAlignment = VerticalAlignment.Center,
			Width = 460.0,
			Background = new SolidColorBrush(Color.FromArgb(byte.MaxValue, 25, 9, 14)),
			BorderBrush = new SolidColorBrush(Color.FromArgb(70, 241, 84, 50)),
			BorderThickness = new Thickness(0.65),
			CornerRadius = new CornerRadius(10.0),
			Padding = new Thickness(24.0, 20.0),
			Child = new StackPanel
			{
				Spacing = 12.0,
				Children = 
				{
					(Control)item,
					(Control)bar,
					(Control)detail,
					(Control)button
				}
			}
		});
		overlay.IsVisible = true;
		string failure = null;
		string download = null;
		try
		{
			download = await banana.Download(file, ModDownloads.Folder(game), new Progress<double>((double p) =>
			{
				bar.Value = p;
				detail.Text = Size((long)((double)file.Size * p)) + " of " + Size(file.Size);
			}), cancel.Token);
		}
		catch (OperationCanceledException) when (cancel.IsCancellationRequested)
		{
			failure = "";
		}
		catch (Exception ex2) when ((ex2 is HttpRequestException || ex2 is TaskCanceledException || ex2 is InvalidDataException || ex2 is IOException || ex2 is UnauthorizedAccessException) ? true : false)
		{
			failure = ((ex2 is TaskCanceledException) ? "GameBanana took too long to answer." : ex2.Message);
		}
		overlay.IsVisible = false;
		overlay.Children.Clear();
		if (failure == null)
		{
			return download;
		}
		if (failure.Length > 0)
		{
			await ShowMessage("Not downloaded", failure);
		}
		else
		{
			SetStatus("Download cancelled.", MutedBrush);
		}
		return null;
	}

	private Image WebImage(string url, int decodeWidth, Stretch stretch)
	{
		Image image = new Image
		{
			Stretch = stretch
		};
		if (webImages.TryGetValue(url, out Bitmap value))
		{
			image.Source = value;
			return image;
		}
		Fill();
		return image;
		async Task Fill()
		{
			try
			{
				Bitmap bitmap;
				using (MemoryStream stream = new MemoryStream(await banana.Image(url)))
				{
					bitmap = ((decodeWidth > 0) ? Bitmap.DecodeToWidth(stream, decodeWidth) : new Bitmap(stream));
				}
				webImages[url] = bitmap;
				image.Source = bitmap;
			}
			catch (Exception)
			{
				webImages[url] = null;
			}
		}
	}

	private static string Ago(DateTimeOffset time)
	{
		if (time == DateTimeOffset.MinValue)
		{
			return "—";
		}
		TimeSpan timeSpan = DateTimeOffset.Now - time;
		double totalDays = timeSpan.TotalDays;
		if (!(totalDays < 1.0))
		{
			if (!(totalDays < 2.0))
			{
				if (!(totalDays < 31.0))
				{
					if (totalDays < 365.0)
					{
						return $"{(int)(timeSpan.TotalDays / 30.0)} month{(((int)(timeSpan.TotalDays / 30.0) == 1) ? "" : "s")} ago";
					}
					return $"{(int)(timeSpan.TotalDays / 365.0)} year{(((int)(timeSpan.TotalDays / 365.0) == 1) ? "" : "s")} ago";
				}
				return $"{(int)timeSpan.TotalDays} days ago";
			}
			return "yesterday";
		}
		return "today";
	}

	private static string Compact(int value)
	{
		if (value < 1000)
		{
			return value.ToString();
		}
		return $"{(double)value / 1000.0:0.#}k";
	}

	private Control BuildIdsPage()
	{
		Grid grid = new Grid
		{
			RowDefinitions = 
			{
				new RowDefinition(GridLength.Auto),
				new RowDefinition(GridLength.Star)
			}
		};
		Grid grid2 = new Grid
		{
			Margin = new Thickness(0.0, 0.0, 0.0, 12.0)
		};
		grid2.ColumnDefinitions.Add(new ColumnDefinition(GridLength.Star));
		grid2.ColumnDefinitions.Add(new ColumnDefinition(GridLength.Auto));
		StackPanel stackPanel = new StackPanel
		{
			Spacing = 3.0,
			VerticalAlignment = VerticalAlignment.Center
		};
		stackPanel.Children.Add(idSummary);
		stackPanel.Children.Add(new TextBlock
		{
			Text = "IDs 0–100 and the Raging Blast 1 roster (120–192) belong to the game: mods never get them.",
			FontSize = 12.0,
			Foreground = MutedBrush,
			TextWrapping = TextWrapping.Wrap
		});
		grid2.Children.Add(stackPanel);
		organizeButton = PrimaryButton("Organize All IDs", Icons.Hash, (object? _, RoutedEventArgs _) =>
		{
			OrganizeClicked();
		});
		organizeButton.Height = 44.0;
		organizeButton.Margin = new Thickness(16.0, 0.0, 0.0, 0.0);
		ToolTip.SetTip(organizeButton, "Gives every mod character its own IDs, in order from 101, skipping the game's.");
		Grid.SetColumn(organizeButton, 1);
		grid2.Children.Add(organizeButton);
		grid.Children.Add(grid2);
		Border border = new Border
		{
			Background = PanelBrush,
			BorderBrush = PanelBorderBrush,
			BorderThickness = new Thickness(0.65),
			CornerRadius = new CornerRadius(12.0),
			ClipToBounds = true,
			Child = new ScrollViewer
			{
				Content = idRows
			}
		};
		Grid.SetRow(border, 1);
		grid.Children.Add(border);
		return grid;
	}

	private List<CharacterSlot> ModSlots()
	{
		return map.Where((CharacterSlot s) => !s.FromGame).ToList();
	}

	private List<CharacterSlot> SameId(CharacterSlot slot)
	{
		HashSet<int> ids = slot.Package.Forms.Select((FormInfo f) => f.Id).ToHashSet();
		return map.Where((CharacterSlot o) => o != slot && o.Package.Forms.Any((FormInfo f) => ids.Contains(f.Id))).ToList();
	}

	private void RebuildIds()
	{
		idRows.Children.Clear();
		organizeButton.IsEnabled = !gameRunning && library != null;
		if (library == null)
		{
			return;
		}
		List<CharacterSlot> list = ModSlots();
		int num = Enumerable.Count(list, (CharacterSlot s) => SameId(s).Count > 0);
		idSummary.Text = ((list.Count == 0) ? "No mod characters installed." : ($"{list.Count} mod character{((list.Count == 1) ? "" : "s")}  ·  " + ((num == 0) ? "every ID is its own" : $"{num} share an ID")));
		TextBlock textBlock = idSummary;
		IBrush foreground;
		if (num <= 0)
		{
			IBrush white = Brushes.White;
			foreground = white;
		}
		else
		{
			foreground = ErrorBrush;
		}
		textBlock.Foreground = foreground;
		int num2 = 0;
		foreach (CharacterSlot item in list)
		{
			idRows.Children.Add(SlotRow(item, num2++));
		}
		if (list.Count == 0)
		{
			idRows.Children.Add(new TextBlock
			{
				Text = "Characters from .rb2mod files show here with their IDs.",
				Opacity = 0.6,
				Margin = new Thickness(18.0),
				HorizontalAlignment = HorizontalAlignment.Center
			});
		}
	}

	private Control SlotRow(CharacterSlot slot, int index)
	{
		List<CharacterSlot> list = SameId(slot);
		Grid grid = new Grid
		{
			MinHeight = 58.0
		};
		grid.ColumnDefinitions.Add(new ColumnDefinition(new GridLength(150.0)));
		grid.ColumnDefinitions.Add(new ColumnDefinition(new GridLength(56.0)));
		grid.ColumnDefinitions.Add(new ColumnDefinition(GridLength.Star));
		grid.ColumnDefinitions.Add(new ColumnDefinition(GridLength.Auto));
		grid.ColumnDefinitions.Add(new ColumnDefinition(new GridLength(52.0)));
		bool flag = list.Count > 0 || slot.Worst == IssueLevel.Error;
		Border item = new Border
		{
			CornerRadius = new CornerRadius(8.0),
			Padding = new Thickness(10.0, 5.0),
			Margin = new Thickness(14.0, 0.0, 8.0, 0.0),
			HorizontalAlignment = HorizontalAlignment.Left,
			VerticalAlignment = VerticalAlignment.Center,
			Background = new SolidColorBrush(flag ? Color.FromArgb(70, byte.MaxValue, 104, 88) : Color.FromArgb(60, 126, 224, 129)),
			Child = new TextBlock
			{
				Text = CharacterIds.Span(slot.Package),
				FontSize = 15.0,
				FontWeight = FontWeight.DemiBold,
				Foreground = (flag ? ErrorBrush : SuccessBrush)
			}
		};
		grid.Children.Add(item);
		Control control = Face(slot.Owner, 40.0);
		control.VerticalAlignment = VerticalAlignment.Center;
		Grid.SetColumn(control, 1);
		grid.Children.Add(control);
		StackPanel stackPanel = new StackPanel
		{
			Spacing = 1.0,
			VerticalAlignment = VerticalAlignment.Center,
			Margin = new Thickness(6.0, 0.0, 10.0, 0.0)
		};
		stackPanel.Children.Add(new TextBlock
		{
			Text = slot.Package.Name,
			FontSize = 14.5,
			FontWeight = FontWeight.DemiBold,
			TextTrimming = TextTrimming.CharacterEllipsis
		});
		int count = slot.Package.Forms.Count;
		string text = ((slot.Owner.Source == ModSource.WorkingFolder) ? "Engine folder" : System.IO.Path.GetFileName(slot.Owner.Path));
		stackPanel.Children.Add(Text(((count > 1) ? $"{count} forms  ·  " : "") + text, 11.5, MutedBrush));
		Grid.SetColumn(stackPanel, 2);
		grid.Children.Add(stackPanel);
		IBrush brush;
		string text3;
		if (list.Count > 0)
		{
			string text2 = "Same ID as " + string.Join(", ", list.Select((CharacterSlot o) => (!o.FromGame) ? o.Package.Name : (o.Package.Name + " (game)")).Distinct());
			brush = ErrorBrush;
			text3 = text2;
		}
		else if (slot.Worst == IssueLevel.Error)
		{
			brush = ErrorBrush;
			text3 = "Uses one of the game's IDs";
		}
		else if (slot.Package.RetailEdit)
		{
			brush = MutedBrush;
			text3 = "Edits a game character";
		}
		else
		{
			CharacterSlot characterSlot = map.FirstOrDefault((CharacterSlot o) => o != slot && !o.FromGame && o.Package.Folder.Length > 4 && slot.Package.Folder.Length > 4 && o.Package.Folder.Substring(3).Equals(slot.Package.Folder.Substring(3), StringComparison.OrdinalIgnoreCase));
			if ((object)characterSlot != null)
			{
				string text4 = "Installed twice (also " + ((characterSlot.Owner.Source == ModSource.WorkingFolder) ? "an Engine folder" : System.IO.Path.GetFileName(characterSlot.Owner.Path)) + ")";
				brush = WarningBrush;
				text3 = text4;
			}
			else if (slot.Issues.Any((IdIssue i) => i.Level == IssueLevel.Warning))
			{
				brush = WarningBrush;
				text3 = "Transforms into a missing ID";
			}
			else
			{
				brush = SuccessBrush;
				text3 = "OK";
			}
		}
		Border border = new Border
		{
			CornerRadius = new CornerRadius(12.0),
			Padding = new Thickness(10.0, 4.0),
			VerticalAlignment = VerticalAlignment.Center,
			BorderBrush = brush,
			BorderThickness = new Thickness(0.8),
			MaxWidth = 300.0,
			Child = new TextBlock
			{
				Text = text3,
				FontSize = 12.0,
				Foreground = brush,
				TextTrimming = TextTrimming.CharacterEllipsis
			}
		};
		if (slot.Issues.Count > 0)
		{
			ToolTip.SetTip(border, string.Join("\n", slot.Issues.Select((IdIssue i) => i.Text)));
		}
		Grid.SetColumn(border, 3);
		grid.Children.Add(border);
		if (slot.Owner.Source == ModSource.Package && !slot.Package.RetailEdit)
		{
			Button button = SmallButton("", Icons.Edit, (object? _, RoutedEventArgs _) =>
			{
				ChangeIdClicked(slot.Owner, slot.Package);
			});
			button.Width = 34.0;
			button.Padding = new Thickness(0.0);
			button.HorizontalContentAlignment = HorizontalAlignment.Center;
			button.HorizontalAlignment = HorizontalAlignment.Center;
			button.IsEnabled = !gameRunning;
			ToolTip.SetTip(button, "Pick its ID yourself");
			Grid.SetColumn(button, 4);
			grid.Children.Add(button);
		}
		return new Border
		{
			Child = grid,
			Background = RowBrush(index),
			Padding = new Thickness(0.0, 3.0)
		};
	}

	private async Task OrganizeClicked()
	{
		if (game == null || library == null)
		{
			return;
		}
		List<IdMove> moves = IdOrganizer.Plan(library, pack: true);
		if (moves.Count == 0)
		{
			await ShowMessage("IDs are organized", "Every mod character already has its own IDs, in order from 101.");
			return;
		}
		StackPanel stackPanel = new StackPanel
		{
			Spacing = 6.0
		};
		foreach (IdMove item in moves)
		{
			Grid grid = new Grid();
			grid.ColumnDefinitions.Add(new ColumnDefinition(new GridLength(46.0)));
			grid.ColumnDefinitions.Add(new ColumnDefinition(GridLength.Star));
			grid.ColumnDefinitions.Add(new ColumnDefinition(GridLength.Auto));
			grid.Children.Add(Face(item.Mod, 34.0));
			StackPanel stackPanel2 = new StackPanel
			{
				Spacing = 0.0,
				VerticalAlignment = VerticalAlignment.Center
			};
			stackPanel2.Children.Add(new TextBlock
			{
				Text = item.Package.Name,
				FontSize = 14.0,
				FontWeight = FontWeight.DemiBold,
				TextTrimming = TextTrimming.CharacterEllipsis
			});
			stackPanel2.Children.Add(new TextBlock
			{
				Text = System.IO.Path.GetFileName(item.Mod.Path),
				FontSize = 11.0,
				Foreground = MutedBrush,
				TextTrimming = TextTrimming.CharacterEllipsis
			});
			Grid.SetColumn(stackPanel2, 1);
			grid.Children.Add(stackPanel2);
			StackPanel stackPanel3 = new StackPanel
			{
				Orientation = Orientation.Horizontal,
				Spacing = 8.0,
				VerticalAlignment = VerticalAlignment.Center
			};
			stackPanel3.Children.Add(Text(CharacterIds.Span(item.Package), 14.0, MutedBrush));
			stackPanel3.Children.Add(Text("→", 14.0, MutedBrush));
			stackPanel3.Children.Add(Text(Moved(item.Package, item.To), 15.0, AccentHotBrush, bold: true));
			Grid.SetColumn(stackPanel3, 2);
			grid.Children.Add(stackPanel3);
			stackPanel.Children.Add(grid);
		}
		StackPanel stackPanel4 = new StackPanel
		{
			Spacing = 12.0,
			MaxWidth = 560.0
		};
		stackPanel4.Children.Add(new TextBlock
		{
			Text = $"{moves.Count} character{((moves.Count == 1) ? "" : "s")} get new IDs:",
			FontSize = 14.0
		});
		stackPanel4.Children.Add(new ScrollViewer
		{
			Content = stackPanel,
			MaxHeight = 340.0
		});
		stackPanel4.Children.Add(new TextBlock
		{
			Text = "Their forms, pictures and transformations move with them. The old files are kept in Mods\\Removed.",
			FontSize = 12.0,
			Opacity = 0.6,
			TextWrapping = TextWrapping.Wrap
		});
		if (await ShowDialog("Organize All IDs", stackPanel4, "Organize", Icons.Hash))
		{
			GameInstall game0 = game;
			List<string> list = await RunBusy($"Moving {moves.Count} character{((moves.Count == 1) ? "" : "s")}…", () => ModActions.Organize(game0, moves));
			Refresh();
			if (list != null)
			{
				SetStatus($"IDs organized: {moves.Count} character{((moves.Count == 1) ? "" : "s")} moved.", SuccessBrush);
			}
		}
	}

	public MainWindow(string? gameFolder, List<string> openFiles, bool preview = false)
	{
		MainWindow mainWindow = this;
		this.preview = preview;
		Title = "Dragon Ball: Raging Blast 2 Mod Manager";
		FontFamily = InterFont;
		Background = new SolidColorBrush(Color.FromArgb(byte.MaxValue, 9, 4, 7));
		if (NativeGame.Picture(AppContext.BaseDirectory, "icon.png") is string icon) Icon = new WindowIcon(icon);
		Width = 1180.0;
		Height = 760.0;
		MinWidth = 960.0;
		MinHeight = 600.0;
		WindowStartupLocation = WindowStartupLocation.CenterScreen;
		game = ((gameFolder != null) ? new GameInstall(gameFolder) : GameInstall.Find(AppContext.BaseDirectory));
		GameInstall gameInstall = game;
		if (gameInstall != null && !gameInstall.Valid)
		{
			game = null;
		}
		Content = BuildShell();
		Refresh();
		if (preview)
		{
			return;
		}
		DispatcherTimer timer = new DispatcherTimer(TimeSpan.FromSeconds(2L), DispatcherPriority.Background, (object? _, EventArgs _) =>
		{
			mainWindow.CheckRunning();
		});
		Opened += (object? _, EventArgs _) =>
		{
			timer.Start();
			mainWindow.CheckRunning();
			if (openFiles.Count > 0)
			{
				mainWindow.InstallAny(openFiles);
			}
			mainWindow.CheckUpdates(manual: false);
			string oneClickLink = Program.OneClickLink;
			if (oneClickLink != null)
			{
				mainWindow.OneClickInstall(oneClickLink);
			}
		};
		Closed += (object? _, EventArgs _) =>
		{
			timer.Stop();
		};
		KeyDown += OnKeyDown;
		StartOneClick();
		DragDrop.SetAllowDrop(this, value: true);
		AddHandler(DragDrop.DragOverEvent, (object? _, DragEventArgs e) =>
		{
			e.DragEffects = ((DroppedMods(e).Count > 0) ? DragDropEffects.Copy : DragDropEffects.None);
		});
		AddHandler(DragDrop.DropEvent, (object? _, DragEventArgs e) =>
		{
			List<string> list = DroppedMods(e);
			if (list != null && list.Count > 0)
			{
				_ = mainWindow.InstallAny(list);
			}
		});
	}

	private static List<string> DroppedMods(DragEventArgs e)
	{
		return (from p in (e.DataTransfer.TryGetFiles() ?? Array.Empty<IStorageItem>()).Select((IStorageItem f) => f.TryGetLocalPath()).OfType<string>()
			where Directory.Exists(p) || p.EndsWith(".rb2mod", StringComparison.OrdinalIgnoreCase) || Enumerable.Contains(GameBananaClient.Archives, System.IO.Path.GetExtension(p).ToLowerInvariant())
			select p).ToList();
	}

	private Control BuildShell()
	{
		Grid grid = new Grid
		{
			Background = Background
		};
		TextElement.SetForeground(grid, Brushes.White);
		Panel panel = new Panel
		{
			ClipToBounds = true,
			IsHitTestVisible = false
		};
		if (NativeGame.Picture(AppContext.BaseDirectory, "background.jpg") is string background)
		{
			panel.Children.Add(new Image
			{
				Source = new Bitmap(background),
				Stretch = Stretch.UniformToFill,
				Opacity = 0.38
			});
		}
		panel.Children.Add(new Border
		{
			Background = new LinearGradientBrush
			{
				StartPoint = new RelativePoint(0.0, 0.5, RelativeUnit.Relative),
				EndPoint = new RelativePoint(1.0, 0.5, RelativeUnit.Relative),
				GradientStops = 
				{
					new GradientStop(Color.FromArgb(235, 9, 4, 7), 0.0),
					new GradientStop(Color.FromArgb(200, 9, 4, 7), 0.55),
					new GradientStop(Color.FromArgb(150, 9, 4, 7), 1.0)
				}
			}
		});
		grid.Children.Add(panel);
		Grid grid2 = new Grid
		{
			Margin = new Thickness(28.0, 18.0, 28.0, 14.0)
		};
		grid2.RowDefinitions.Add(new RowDefinition(GridLength.Auto));
		grid2.RowDefinitions.Add(new RowDefinition(GridLength.Auto));
		grid2.RowDefinitions.Add(new RowDefinition(GridLength.Star));
		grid2.RowDefinitions.Add(new RowDefinition(GridLength.Auto));
		grid2.Children.Add(BuildHeader());
		Control control = BuildTabs();
		Grid.SetRow(control, 1);
		grid2.Children.Add(control);
		installedPage = BuildInstalledPage();
		idsPage = BuildIdsPage();
		noGamePage = BuildNoGamePage();
		pageHost.Children.Add(installedPage);
		pageHost.Children.Add(idsPage);
		browsePage = BuildBrowsePage();
		pageHost.Children.Add(browsePage);
		pageHost.Children.Add(noGamePage);
		Grid.SetRow(pageHost, 2);
		grid2.Children.Add(pageHost);
		statusText.Margin = new Thickness(2.0, 10.0, 0.0, 0.0);
		Grid.SetRow(statusText, 3);
		grid2.Children.Add(statusText);
		grid.Children.Add(grid2);
		overlay.Background = new SolidColorBrush(Color.FromArgb(160, 0, 0, 0));
		grid.Children.Add(overlay);
		return grid;
	}

	private Control BuildHeader()
	{
		Grid grid = new Grid
		{
			ColumnDefinitions = 
			{
				new ColumnDefinition(GridLength.Star),
				new ColumnDefinition(GridLength.Auto)
			}
		};
		StackPanel stackPanel = new StackPanel
		{
			Spacing = 1.0
		};
		stackPanel.Children.Add(new TextBlock
		{
			Text = "DRAGON BALL: RAGING BLAST 2",
			FontSize = 11.0,
			LetterSpacing = 1.7,
			FontWeight = FontWeight.DemiBold,
			Foreground = AccentHotBrush
		});
		stackPanel.Children.Add(new TextBlock
		{
			Text = "Mod Manager",
			FontSize = 28.0,
			FontWeight = FontWeight.DemiBold
		});
		stackPanel.Children.Add(gameText);
		grid.Children.Add(stackPanel);
		StackPanel stackPanel2 = new StackPanel
		{
			Orientation = Orientation.Horizontal,
			Spacing = 8.0,
			VerticalAlignment = VerticalAlignment.Center
		};
		addButton = PrimaryButton("Add Mod", Icons.Add, (object? _, RoutedEventArgs _) =>
		{
			AddClicked();
		});
		ToolTip.SetTip(addButton, "A .rb2mod, a .zip / .7z / .rar (or drag them here)");
		stackPanel2.Children.Add(addButton);
		Button button = GhostButton("Add Mod Folder", Icons.Folder, (object? _, RoutedEventArgs _) =>
		{
			AddFolderClicked();
		});
		ToolTip.SetTip(button, "A mod folder from anywhere: its model files go in as a replacement mod (or drag the folder here)");
		stackPanel2.Children.Add(button);
		stackPanel2.Children.Add(GhostButton("Mods Folder", Icons.Folder, (object? _, RoutedEventArgs _) =>
		{
			OpenModsFolder();
		}));
		Button button2 = GhostButton("", Icons.Sync, (object? _, RoutedEventArgs _) =>
		{
			Refresh();
			SetStatus("Read the mods again.", MutedBrush);
		});
		button2.MinWidth = 42.0;
		ToolTip.SetTip(button2, "Read the mods again (F5)");
		stackPanel2.Children.Add(button2);
		playButton = PrimaryButton("Play", Icons.Play, (object? _, RoutedEventArgs _) =>
		{
			PlayClicked();
		});
		playButton.Margin = new Thickness(10.0, 0.0, 0.0, 0.0);
		ToolTip.SetTip(playButton, "Start Raging Blast 2 with the mods turned on");
		stackPanel2.Children.Add(playButton);
		Grid.SetColumn(stackPanel2, 1);
		grid.Children.Add(stackPanel2);
		return grid;
	}

	private Control BuildTabs()
	{
		Grid grid = new Grid
		{
			Margin = new Thickness(0.0, 16.0, 0.0, 12.0),
			ColumnDefinitions = 
			{
				new ColumnDefinition(GridLength.Auto),
				new ColumnDefinition(GridLength.Star)
			}
		};
		StackPanel stackPanel = new StackPanel
		{
			Orientation = Orientation.Horizontal,
			Spacing = 4.0
		};
		installedTab = TabButton("Installed", Icons.Puzzle, "installed");
		idsTab = TabButton("Character IDs", Icons.Hash, "ids");
		stackPanel.Children.Add(installedTab);
		stackPanel.Children.Add(idsTab);
		browseTab = TabButton("Browse Mods", Icons.Download, "browse");
		stackPanel.Children.Add(browseTab);
		grid.Children.Add(stackPanel);
		StackPanel stackPanel2 = new StackPanel
		{
			Orientation = Orientation.Horizontal,
			Spacing = 8.0
		};
		stackPanel2.Children.Add(IconPath(Icons.Warning, 16.0, WarningBrush));
		stackPanel2.Children.Add(new TextBlock
		{
			Text = "The game is running: close it to change mods.",
			FontSize = 13.0,
			VerticalAlignment = VerticalAlignment.Center
		});
		runningBanner.Child = stackPanel2;
		runningBanner.Padding = new Thickness(12.0, 7.0);
		runningBanner.CornerRadius = new CornerRadius(8.0);
		runningBanner.Background = new SolidColorBrush(Color.FromArgb(150, 70, 44, 10));
		runningBanner.HorizontalAlignment = HorizontalAlignment.Right;
		runningBanner.VerticalAlignment = VerticalAlignment.Center;
		runningBanner.IsVisible = false;
		Grid.SetColumn(runningBanner, 1);
		grid.Children.Add(runningBanner);
		return grid;
	}

	private Button TabButton(string text, Geometry icon, string target)
	{
		Button button = new Button();
		button.Content = ButtonContent(icon, text, 15.0);
		button.Height = 38.0;
		button.Padding = new Thickness(14.0, 6.0);
		button.CornerRadius = new CornerRadius(9.0);
		button.BorderThickness = new Thickness(0.0);
		button.FontSize = 14.0;
		button.Click += (object? _, RoutedEventArgs _) =>
		{
			ShowPage(target);
		};
		return button;
	}

	private Control BuildInstalledPage()
	{
		Grid grid = new Grid
		{
			ColumnDefinitions = 
			{
				new ColumnDefinition(GridLength.Star)
			}
		};
		ColumnDefinition panel = new ColumnDefinition(new GridLength(360.0));
		grid.ColumnDefinitions.Add(panel);
		grid.SizeChanged += (object? _, SizeChangedEventArgs e) =>
		{
			panel.Width = new GridLength(Math.Clamp(Math.Round(e.NewSize.Width * 0.3), 360.0, 460.0));
		};
		Grid grid2 = new Grid
		{
			RowDefinitions = 
			{
				new RowDefinition(GridLength.Auto),
				new RowDefinition(GridLength.Auto),
				new RowDefinition(GridLength.Star)
			}
		};
		Grid grid3 = new Grid
		{
			Margin = new Thickness(0.0, 0.0, 0.0, 8.0)
		};
		grid3.ColumnDefinitions.Add(new ColumnDefinition(GridLength.Star));
		grid3.ColumnDefinitions.Add(new ColumnDefinition(GridLength.Auto));
		search.Watermark = "Search mods…";
		search.Height = 36.0;
		search.FontSize = 14.0;
		search.VerticalContentAlignment = VerticalAlignment.Center;
		search.TextChanged += (object? _, TextChangedEventArgs _) =>
		{
			RebuildInstalled();
		};
		grid3.Children.Add(search);
		sortBox.ItemsSource = SortChoices.Select((string c) => "Sort: " + c).ToList();
		sortBox.SelectedIndex = 0;
		sortBox.Height = 36.0;
		sortBox.FontSize = 13.0;
		sortBox.MinWidth = 136.0;
		sortBox.Margin = new Thickness(10.0, 0.0, 0.0, 0.0);
		sortBox.VerticalContentAlignment = VerticalAlignment.Center;
		sortBox.SelectionChanged += (object? _, SelectionChangedEventArgs _) =>
		{
			RebuildInstalled();
		};
		grid3.ColumnDefinitions.Insert(1, new ColumnDefinition(GridLength.Auto));
		Grid.SetColumn(sortBox, 1);
		grid3.Children.Add(sortBox);
		modCount.FontSize = 13.0;
		modCount.Opacity = 0.7;
		modCount.VerticalAlignment = VerticalAlignment.Center;
		modCount.Margin = new Thickness(14.0, 0.0, 2.0, 0.0);
		Grid.SetColumn(modCount, 2);
		grid3.Children.Add(modCount);
		grid3.ColumnDefinitions.Add(new ColumnDefinition(GridLength.Auto));
		Button button = BuildUpdatesButton();
		Grid.SetColumn(button, 3);
		grid3.Children.Add(button);
		grid2.Children.Add(grid3);
		Grid grid4 = ModRowGrid();
		grid4.Margin = new Thickness(0.0, 0.0, 0.0, 4.0);
		AddCell(grid4, 0, Text("ON", 11.0, MutedBrush, bold: true));
		AddCell(grid4, 2, Text("NAME", 11.0, MutedBrush, bold: true));
		AddCell(grid4, 3, Text("IDS", 11.0, MutedBrush, bold: true));
		AddCell(grid4, 4, Text("AUTHOR", 11.0, MutedBrush, bold: true));
		AddCell(grid4, 5, Text("VERSION", 11.0, MutedBrush, bold: true));
		Grid.SetRow(grid4, 1);
		grid2.Children.Add(grid4);
		Border border = new Border
		{
			Background = PanelBrush,
			BorderBrush = PanelBorderBrush,
			BorderThickness = new Thickness(0.65),
			CornerRadius = new CornerRadius(10.0),
			ClipToBounds = true,
			Child = new ScrollViewer
			{
				Content = modList
			}
		};
		Grid.SetRow(border, 2);
		grid2.Children.Add(border);
		grid.Children.Add(grid2);
		detailHost.Margin = new Thickness(14.0, 0.0, 0.0, 0.0);
		Grid.SetColumn(detailHost, 1);
		grid.Children.Add(detailHost);
		return grid;
	}

	private static Grid ModRowGrid()
	{
		Grid grid = new Grid();
		double[] array = new double[6] { 46.0, 52.0, -1.0, 118.0, 120.0, 70.0 };
		foreach (double num in array)
		{
			grid.ColumnDefinitions.Add(new ColumnDefinition((num < 0.0) ? GridLength.Star : new GridLength(num)));
		}
		return grid;
	}

	private static void AddCell(Grid row, int column, Control cell)
	{
		cell.VerticalAlignment = VerticalAlignment.Center;
		if (cell is TextBlock textBlock)
		{
			textBlock.TextTrimming = TextTrimming.CharacterEllipsis;
			textBlock.TextWrapping = TextWrapping.NoWrap;
		}
		Border border = new Border
		{
			Child = cell,
			Padding = new Thickness((column == 0) ? 14 : 6, 0.0, 6.0, 0.0),
			VerticalAlignment = VerticalAlignment.Center
		};
		Grid.SetColumn(border, column);
		row.Children.Add(border);
	}

	private Control BuildNoGamePage()
	{
		StackPanel stackPanel = new StackPanel
		{
			Spacing = 12.0,
			HorizontalAlignment = HorizontalAlignment.Center,
			VerticalAlignment = VerticalAlignment.Center,
			MaxWidth = 520.0,
			Children = 
			{
				(Control)IconPath(Icons.Folder, 40.0, AccentHotBrush),
				(Control)new TextBlock
				{
					Text = "Where is Raging Blast 2?",
					FontSize = 22.0,
					FontWeight = FontWeight.DemiBold,
					HorizontalAlignment = HorizontalAlignment.Center
				},
				(Control)new TextBlock
				{
					Text = "The Mod Manager goes in the game folder, beside the game program. It is not there now: choose the game folder.",
					TextWrapping = TextWrapping.Wrap,
					TextAlignment = TextAlignment.Center,
					Opacity = 0.75
				}
			}
		};
		Button button = PrimaryButton("Choose the Game Folder", Icons.Folder, (object? _, RoutedEventArgs _) =>
		{
			ChooseGameClicked();
		});
		button.HorizontalAlignment = HorizontalAlignment.Center;
		stackPanel.Children.Add(button);
		return stackPanel;
	}

	private void Refresh()
	{
		string path = selected?.Path;
		if (game == null)
		{
			library = null;
			map = new List<CharacterSlot>();
			selected = null;
			gameText.Text = "No game folder";
		}
		else
		{
			ReplaceMods.RepairPs3Manifests(game);
			library = ModLibrary.Scan(game);
			if (!game.GameRunning())
			{
				List<string> list = ChipRenders.Tidy(library);
				if (list != null && list.Count > 0)
				{
					SetStatus($"Character Select pictures tidied: {list.Count} old picture{((list.Count == 1) ? "" : "s")} moved to ModManager\\Removed\\Chips.", MutedBrush);
				}
			}
			map = CharacterIds.Map(library);
			ReadReplaceClashes();
			selected = library.Mods.FirstOrDefault((InstalledMod m) => string.Equals(m.Path, path, StringComparison.OrdinalIgnoreCase)) ?? library.Mods.FirstOrDefault();
			gameText.Text = game.Root;
		}
		RebuildInstalled();
		RebuildIds();
		ShowPage(page);
	}

	private void ShowPage(string target)
	{
		page = target;
		installedPage.IsVisible = game != null && page == "installed";
		idsPage.IsVisible = game != null && page == "ids";
		browsePage.IsVisible = game != null && page == "browse";
		if (browsePage.IsVisible)
		{
			BrowseShown();
		}
		noGamePage.IsVisible = game == null;
		(Button, string)[] array = new (Button, string)[3]
		{
			(installedTab, "installed"),
			(idsTab, "ids"),
			(browseTab, "browse")
		};
		for (int i = 0; i < array.Length; i++)
		{
			(Button, string) tuple = array[i];
			Button item = tuple.Item1;
			bool flag = tuple.Item2 == page;
			item.Background = (flag ? new SolidColorBrush(Color.FromArgb(230, 52, 22, 24)) : new SolidColorBrush(Color.FromArgb(110, 18, 12, 16)));
			IBrush foreground;
			if (!flag)
			{
				foreground = MutedBrush;
			}
			else
			{
				IBrush white = Brushes.White;
				foreground = white;
			}
			item.Foreground = foreground;
			item.BorderThickness = new Thickness(0.0, 0.0, 0.0, flag ? 2 : 0);
			item.BorderBrush = AccentBrush;
			item.IsEnabled = game != null;
		}
		addButton.IsEnabled = game != null;
		playButton.IsEnabled = game != null && !gameRunning;
	}

	private void CheckRunning()
	{
		bool flag = game?.GameRunning() ?? false;
		if (flag != gameRunning)
		{
			gameRunning = flag;
			runningBanner.IsVisible = flag;
			playButton.IsEnabled = game != null && !flag;
			RebuildInstalled();
			RebuildIds();
		}
	}

	private void SetStatus(string text, IBrush brush)
	{
		statusText.Text = text;
		statusText.Foreground = brush;
	}

	private IEnumerable<CharacterSlot> SlotsOf(InstalledMod mod)
	{
		return map.Where((CharacterSlot s) => s.Owner == mod);
	}

	private Bitmap? Preview(InstalledMod mod)
	{
		byte[] array = mod.Info?.Preview;
		if (array == null)
		{
			return null;
		}
		string key = $"{mod.Path}|{array.Length}|{(File.Exists(mod.Path) ? File.GetLastWriteTimeUtc(mod.Path).Ticks : 0)}";
		if (previews.TryGetValue(key, out Bitmap value))
		{
			return value;
		}
		Bitmap bitmap = null;
		try
		{
			bitmap = new Bitmap(new MemoryStream(array));
		}
		catch (Exception)
		{
		}
		return previews[key] = bitmap;
	}

	private void RebuildInstalled()
	{
		rebuilding = true;
		modList.Children.Clear();
		string query;
		int index;
		if (library != null)
		{
			List<InstalledMod> mods = library.Mods;
			List<InstalledMod> list = mods.Where((InstalledMod m) => m.Source == ModSource.Package).ToList();
			long num = 0L;
			foreach (InstalledMod item in list)
			{
				try
				{
					num += new FileInfo(item.Path).Length;
				}
				catch (IOException)
				{
				}
			}
			int num2 = Enumerable.Count(mods, (InstalledMod m) => m.Source == ModSource.Replace);
			modCount.Text = $"{list.Count} mod{((list.Count == 1) ? "" : "s")}{((num2 > 0) ? $" + {num2} replacement{((num2 == 1) ? "" : "s")}" : "")}  ·  {Enumerable.Count(mods, (InstalledMod m) =>
			{
				bool flag = m.Enabled;
				if (flag)
				{
					ModSource source = m.Source;
					bool flag2 = ((source == ModSource.Package || source == ModSource.Replace) ? true : false);
					flag = flag2;
				}
				return flag;
			})} on  ·  {Size(num)}";
			if (mods.Count == 0)
			{
				StackPanel stackPanel = new StackPanel
				{
					Spacing = 10.0,
					Margin = new Thickness(0.0, 70.0, 0.0, 70.0),
					HorizontalAlignment = HorizontalAlignment.Center
				};
				stackPanel.Children.Add(IconPath(Icons.Puzzle, 40.0, AccentHotBrush));
				stackPanel.Children.Add(new TextBlock
				{
					Text = "No mods yet",
					FontSize = 20.0,
					FontWeight = FontWeight.DemiBold,
					HorizontalAlignment = HorizontalAlignment.Center
				});
				stackPanel.Children.Add(new TextBlock
				{
					Text = "Add a .rb2mod file, or drop one on this window.",
					Opacity = 0.7,
					HorizontalAlignment = HorizontalAlignment.Center
				});
				modList.Children.Add(stackPanel);
			}
			query = search.Text?.Trim() ?? "";
			index = 0;
			Section(null, list);
			Section("REPLACEMENTS", mods.Where((InstalledMod m) => m.Source == ModSource.Replace));
			Section("ENGINE WORKING FOLDERS", mods.Where((InstalledMod m) => m.Source == ModSource.WorkingFolder));
			if (query.Length > 0 && index == 0)
			{
				modList.Children.Add(new TextBlock
				{
					Text = "No mod matches \"" + query + "\".",
					Opacity = 0.6,
					Margin = new Thickness(14.0, 16.0)
				});
			}
		}
		detailHost.Child = ((selected == null) ? null : Detail(selected));
		rebuilding = false;
		bool Matches(InstalledMod mod)
		{
			if (query.Length != 0 && !mod.Name.Contains(query, StringComparison.OrdinalIgnoreCase) && !System.IO.Path.GetFileName(mod.Path).Contains(query, StringComparison.OrdinalIgnoreCase))
			{
				ModInfo? info = mod.Info;
				if ((object)info == null || !info.Author.Contains(query, StringComparison.OrdinalIgnoreCase))
				{
					return mod.Packages.Any((PackageInfo p) => p.Name.Contains(query, StringComparison.OrdinalIgnoreCase) || p.Forms.Any((FormInfo f) => f.Id.ToString() == query));
				}
			}
			return true;
		}
		void Section(string? title, IEnumerable<InstalledMod> source)
		{
			List<InstalledMod> list2 = Sorted(source.Where(Matches)).ToList();
			if (list2.Count == 0)
			{
				return;
			}
			if (title != null)
			{
				modList.Children.Add(new Border
				{
					Padding = new Thickness(14.0, 12.0, 14.0, 6.0),
					Child = new TextBlock
					{
						Text = $"{title}  ·  {list2.Count}",
						FontSize = 11.0,
						LetterSpacing = 1.5,
						FontWeight = FontWeight.DemiBold,
						Foreground = AccentHotBrush
					}
				});
			}
			foreach (InstalledMod item2 in list2)
			{
				modList.Children.Add(ModRow(item2, index++));
			}
		}
	}

	private IEnumerable<InstalledMod> Sorted(IEnumerable<InstalledMod> mods)
	{
		IOrderedEnumerable<InstalledMod> orderedEnumerable = mods.OrderBy(FirstId).ThenBy((InstalledMod m) => m.Name, StringComparer.OrdinalIgnoreCase);
		return SortChoices[Math.Clamp(sortBox.SelectedIndex, 0, SortChoices.Length - 1)] switch
		{
			"Name" => (IEnumerable<InstalledMod>)mods.OrderBy((InstalledMod m) => m.Name, StringComparer.OrdinalIgnoreCase).ThenBy(FirstId), 
			"Enabled first" => orderedEnumerable.OrderByDescending((InstalledMod m) => m.Enabled), 
			"Disabled first" => orderedEnumerable.OrderBy((InstalledMod m) => m.Enabled), 
			"Author" => mods.OrderBy((InstalledMod m) =>
			{
				string text = m.Info?.Author;
				return (text == null || text.Length <= 0) ? "\uffff" : text;
			}, StringComparer.OrdinalIgnoreCase).ThenBy(FirstId).ThenBy((InstalledMod m) => m.Name, StringComparer.OrdinalIgnoreCase), 
			_ => orderedEnumerable, 
		};
		static int FirstId(InstalledMod mod)
		{
			return (from f in mod.Packages.SelectMany((PackageInfo p) => p.Forms)
				select f.Id).DefaultIfEmpty(int.MaxValue).Min();
		}
	}

	private static string Size(long bytes)
	{
		if (bytes >= 1073741824)
		{
			return $"{(double)bytes / 1073741824.0:0.0} GB";
		}
		return $"{(double)bytes / 1048576.0:0} MB";
	}

	private Control ModRow(InstalledMod mod, int index)
	{
		Grid grid = ModRowGrid();
		grid.MinHeight = 50.0;
		ModSource source = mod.Source;
		if ((source == ModSource.Package || source == ModSource.Replace) ? true : false)
		{
			CheckBox check = new CheckBox
			{
				IsChecked = mod.Enabled,
				IsEnabled = !gameRunning,
				MinWidth = 0.0,
				Padding = new Thickness(0.0)
			};
			ToolTip.SetTip(check, mod.Enabled ? "On: the game loads it" : "Off: the game doesn't load it");
			check.IsCheckedChanged += (object? _, RoutedEventArgs _) =>
			{
				if (!rebuilding)
				{
					SetEnabledClicked(mod, check.IsChecked == true);
				}
			};
			AddCell(grid, 0, check);
		}
		else
		{
			Avalonia.Controls.Shapes.Path path = IconPath(Icons.Folder, 15.0, MutedBrush);
			ToolTip.SetTip(path, "Engine working folder: the game always reads it");
			AddCell(grid, 0, path);
		}
		AddCell(grid, 1, Face(mod, 40.0));
		StackPanel stackPanel = new StackPanel
		{
			Spacing = 1.0,
			Opacity = (mod.Enabled ? 1.0 : 0.5)
		};
		StackPanel stackPanel2 = new StackPanel
		{
			Orientation = Orientation.Horizontal,
			Spacing = 8.0
		};
		stackPanel2.Children.Add(new TextBlock
		{
			Text = mod.Name,
			FontSize = 14.0,
			FontWeight = FontWeight.DemiBold,
			TextTrimming = TextTrimming.CharacterEllipsis,
			VerticalAlignment = VerticalAlignment.Center
		});
		IssueLevel? issueLevel = (from s in SlotsOf(mod)
			select s.Worst).Max();
		if ((object)UpdateFor(mod) != null)
		{
			stackPanel2.Children.Add(Badge("Update", AccentHotBrush));
		}
		if (mod.Error != null)
		{
			stackPanel2.Children.Add(Badge("Broken", ErrorBrush));
		}
		else if (ClashesOf(mod).Count > 0)
		{
			stackPanel2.Children.Add(Badge("Same files", ErrorBrush));
		}
		else if (mod.Enabled && issueLevel == IssueLevel.Error)
		{
			stackPanel2.Children.Add(Badge("ID clash", ErrorBrush));
		}
		else if (mod.Enabled && issueLevel == IssueLevel.Warning)
		{
			stackPanel2.Children.Add(Badge("Check IDs", WarningBrush));
		}
		stackPanel.Children.Add(stackPanel2);
		Controls children = stackPanel.Children;
		TextBlock textBlock = new TextBlock();
		object obj = mod.Error;
		if (obj == null)
		{
			ReplaceMod replacement = mod.Replacement;
			if ((object)replacement == null)
			{
				obj = System.IO.Path.GetFileName(mod.Path);
			}
			else
			{
				obj = ((replacement.Keys.Count > 0) ? ("Replaces " + ReplaceMods.Describe(replacement.Keys)) : "No model file the game loads");
			}
		}
		textBlock.Text = (string?)obj;
		textBlock.FontSize = 11.5;
		textBlock.TextTrimming = TextTrimming.CharacterEllipsis;
		textBlock.Foreground = ((mod.Error == null) ? MutedBrush : ErrorBrush);
		children.Add(textBlock);
		AddCell(grid, 2, stackPanel);
		string text = string.Join("  ", mod.Packages.Select((PackageInfo p) => p.Kind switch
		{
			"character" => p.RetailEdit ? $"edits {p.Id}" : CharacterIds.Span(p), 
			"maps" => "stages", 
			"replace" => "—", 
			_ => "game files", 
		}));
		AddCell(grid, 3, Text(text, 13.0, (issueLevel == IssueLevel.Error && mod.Enabled) ? ErrorBrush : null));
		string text2 = mod.Info?.Author;
		AddCell(grid, 4, Text((text2 != null && text2.Length > 0) ? text2 : "—", 13.0, MutedBrush));
		string text3 = mod.Info?.Version;
		AddCell(grid, 5, Text((text3 != null && text3.Length > 0) ? text3 : "—", 13.0, MutedBrush));
		bool flag = mod == selected;
		Border border = new Border
		{
			Child = grid,
			Padding = new Thickness(0.0, 4.0)
		};
		IBrush background;
		if (!flag)
		{
			background = RowBrush(index);
		}
		else
		{
			IBrush brush = new SolidColorBrush(Color.FromArgb(100, 241, 84, 50));
			background = brush;
		}
		border.Background = background;
		IBrush borderBrush;
		if (!flag)
		{
			IBrush brush = Brushes.Transparent;
			borderBrush = brush;
		}
		else
		{
			borderBrush = AccentHotBrush;
		}
		border.BorderBrush = borderBrush;
		border.BorderThickness = new Thickness(3.0, 0.0, 0.0, 0.0);
		border.Cursor = new Cursor(StandardCursorType.Hand);
		Border host = border;
		if (!flag)
		{
			IBrush rest = host.Background;
			host.PointerEntered += (object? _, PointerEventArgs _) =>
			{
				host.Background = new SolidColorBrush(Color.FromArgb(70, byte.MaxValue, 129, 90));
			};
			host.PointerExited += (object? _, PointerEventArgs _) =>
			{
				host.Background = rest;
			};
		}
		host.PointerPressed += (object? _, PointerPressedEventArgs e) =>
		{
			if ((!(e.Source is Visual visual) || visual.FindAncestorOfType<CheckBox>(includeSelf: true) == null) && !e.GetCurrentPoint(host).Properties.IsRightButtonPressed)
			{
				selected = mod;
				RebuildInstalled();
			}
		};
		host.ContextMenu = RowMenu(mod);
		return host;
	}

	private ContextMenu RowMenu(InstalledMod mod)
	{
		List<Control> list = new List<Control>();
		ModSource source = mod.Source;
		bool flag = ((source == ModSource.Package || source == ModSource.Replace) ? true : false);
		bool flag2 = flag;
		if (flag2)
		{
			list.Add(Item(mod.Enabled ? "Turn Off" : "Turn On", mod.Enabled ? Icons.Close : Icons.Check, () =>
			{
				SetEnabledClicked(mod, !mod.Enabled);
			}, !gameRunning));
		}
		list.Add(Item("Show in Folder", Icons.Folder, () =>
		{
			ShowInFolder(mod.Path);
		}));
		if (flag2)
		{
			list.Add(new Separator());
			list.Add(Item("Remove (keep a copy)", Icons.Trash, () =>
			{
				RemoveClicked(mod);
			}, !gameRunning));
			list.Add(Item("Delete", Icons.Trash, () =>
			{
				DeleteClicked(mod);
			}, !gameRunning, danger: true));
		}
		return new ContextMenu
		{
			ItemsSource = list
		};
		static MenuItem Item(string header, Geometry icon, Action click, bool enabled = true, bool danger = false)
		{
			MenuItem menuItem = new MenuItem
			{
				Header = header,
				Icon = IconPath(icon, 14.0, danger ? ErrorBrush : MutedBrush),
				IsEnabled = enabled
			};
			if (danger)
			{
				menuItem.Foreground = ErrorBrush;
			}
			menuItem.Click += (object? _, RoutedEventArgs _) =>
			{
				click();
			};
			return menuItem;
		}
	}

	private async Task DeleteClicked(InstalledMod mod)
	{
		if (game == null)
		{
			return;
		}
		TextBlock body = new TextBlock
		{
			Text = mod.Name + " is deleted from the game and goes to the Recycle Bin.",
			TextWrapping = TextWrapping.Wrap,
			FontSize = 14.0,
			MaxWidth = 560.0
		};
		if (await ShowDialog("Delete Mod", body, "Delete", Icons.Trash, danger: true))
		{
			GameInstall game0 = game;
			string text = await RunBusy("Deleting…", () =>
			{
				ModActions.Delete(game0, mod);
				return "deleted";
			});
			if (selected == mod)
			{
				selected = null;
			}
			Refresh();
			if (text != null)
			{
				SetStatus(mod.Name + " deleted (it is in the Recycle Bin).", MutedBrush);
			}
		}
	}

	private static Border Badge(string text, IBrush brush)
	{
		return new Border
		{
			CornerRadius = new CornerRadius(5.0),
			Padding = new Thickness(6.0, 1.0),
			BorderBrush = brush,
			BorderThickness = new Thickness(0.8),
			VerticalAlignment = VerticalAlignment.Center,
			Child = new TextBlock
			{
				Text = text,
				FontSize = 10.5,
				Foreground = brush
			}
		};
	}

	private Control Detail(InstalledMod mod)
	{
		StackPanel stackPanel = new StackPanel
		{
			Spacing = 10.0
		};
		Control control = Picture(mod, 328.0, 340.0);
		control.Width = double.NaN;
		stackPanel.Children.Add(control);
		stackPanel.Children.Add(new TextBlock
		{
			Text = mod.Name,
			FontSize = 20.0,
			FontWeight = FontWeight.DemiBold,
			TextWrapping = TextWrapping.Wrap
		});
		ModUpdate modUpdate = UpdateFor(mod);
		if ((object)modUpdate != null)
		{
			stackPanel.Children.Add(UpdateBanner(modUpdate));
		}
		ModInfo info = mod.Info;
		if ((object)info != null)
		{
			List<string> list = new List<string>();
			if (info.Author.Length > 0)
			{
				list.Add("by " + info.Author);
			}
			if (info.Version.Length > 0)
			{
				list.Add("version " + info.Version);
			}
			if (list.Count > 0)
			{
				stackPanel.Children.Add(new TextBlock
				{
					Text = string.Join("  ·  ", list),
					FontSize = 13.0,
					Opacity = 0.65,
					Margin = new Thickness(0.0, -6.0, 0.0, 0.0)
				});
			}
			if (info.Description.Length > 0)
			{
				stackPanel.Children.Add(new TextBlock
				{
					Text = info.Description,
					FontSize = 13.0,
					Opacity = 0.82,
					TextWrapping = TextWrapping.Wrap
				});
			}
		}
		if (mod.Error != null)
		{
			stackPanel.Children.Add(new TextBlock
			{
				Text = "This file can't be used: " + mod.Error,
				Foreground = ErrorBrush,
				TextWrapping = TextWrapping.Wrap
			});
		}
		if (mod.Source == ModSource.Replace)
		{
			stackPanel.Children.Add(ReplaceDetail(mod));
		}
		foreach (PackageInfo package in mod.Packages.Where((PackageInfo p) => p.Kind != "replace"))
		{
			StackPanel stackPanel2 = new StackPanel
			{
				Spacing = 5.0
			};
			if (package.Kind == "character")
			{
				Grid grid = new Grid();
				grid.ColumnDefinitions.Add(new ColumnDefinition(GridLength.Star));
				grid.ColumnDefinitions.Add(new ColumnDefinition(GridLength.Auto));
				StackPanel stackPanel3 = new StackPanel
				{
					Spacing = 1.0
				};
				stackPanel3.Children.Add(new TextBlock
				{
					Text = package.Name,
					FontSize = 15.0,
					FontWeight = FontWeight.DemiBold,
					TextTrimming = TextTrimming.CharacterEllipsis
				});
				stackPanel3.Children.Add(Text(package.RetailEdit ? $"Changes the game's character {package.Id}" : $"{((package.Forms.Count == 1) ? "ID" : "IDs")} {CharacterIds.Span(package)}  ·  {package.Forms.Count} form{((package.Forms.Count == 1) ? "" : "s")}", 12.0, MutedBrush));
				grid.Children.Add(stackPanel3);
				if (mod.Source == ModSource.Package && !package.RetailEdit)
				{
					Button button = SmallButton("Change ID", Icons.Edit, (object? _, RoutedEventArgs _) =>
					{
						ChangeIdClicked(mod, package);
					});
					button.IsEnabled = !gameRunning;
					Grid.SetColumn(button, 1);
					grid.Children.Add(button);
				}
				stackPanel2.Children.Add(grid);
				if (package.Forms.Count > 1)
				{
					StackPanel stackPanel4 = new StackPanel
					{
						Spacing = 1.0,
						Margin = new Thickness(0.0, 2.0, 0.0, 0.0)
					};
					foreach (FormInfo form in package.Forms)
					{
						stackPanel4.Children.Add(Text($"{form.Id}   {((form.Name.Length > 0) ? form.Name : "—")}{((form.Destinations.Count > 0) ? ("   → " + string.Join(", ", form.Destinations)) : "")}", 12.0, MutedBrush));
					}
					stackPanel2.Children.Add(stackPanel4);
				}
				if (mod.Enabled)
				{
					foreach (IdIssue item in map.Where((CharacterSlot s) => s.Owner == mod && s.Package == package).SelectMany((CharacterSlot s) => s.Issues))
					{
						stackPanel2.Children.Add(IssueLine(item));
					}
				}
			}
			else
			{
				stackPanel2.Children.Add(new TextBlock
				{
					Text = ((package.Kind == "maps") ? "Stages" : "Game files"),
					FontSize = 15.0,
					FontWeight = FontWeight.DemiBold
				});
				stackPanel2.Children.Add(Text((package.Kind == "maps") ? "New stages for Stage Select." : "Replaces some of the game's files.", 12.0, MutedBrush));
			}
			stackPanel.Children.Add(new Border
			{
				Child = stackPanel2,
				Padding = new Thickness(12.0, 10.0),
				CornerRadius = new CornerRadius(10.0),
				Background = new SolidColorBrush(Color.FromArgb(120, 0, 0, 0))
			});
		}
		if (mod.Source == ModSource.WorkingFolder)
		{
			stackPanel.Children.Add(new TextBlock
			{
				Text = "A working folder of the Raging Blast Engine: the game reads it as it is. Change it (and its ID) in the Engine.",
				FontSize = 12.0,
				Opacity = 0.65,
				TextWrapping = TextWrapping.Wrap
			});
		}
		StackPanel stackPanel5 = new StackPanel
		{
			Orientation = Orientation.Horizontal,
			Spacing = 8.0,
			Margin = new Thickness(0.0, 4.0, 0.0, 0.0)
		};
		stackPanel5.Children.Add(SmallButton("Show in Folder", Icons.Folder, (object? _, RoutedEventArgs _) =>
		{
			ShowInFolder(mod.Path);
		}));
		ModSource source = mod.Source;
		if ((source == ModSource.Package || source == ModSource.Replace) ? true : false)
		{
			Button button2 = SmallButton("Remove", Icons.Trash, (object? _, RoutedEventArgs _) =>
			{
				RemoveClicked(mod);
			});
			button2.IsEnabled = !gameRunning;
			stackPanel5.Children.Add(button2);
		}
		stackPanel.Children.Add(stackPanel5);
		return new Border
		{
			Background = PanelBrush,
			BorderBrush = PanelBorderBrush,
			BorderThickness = new Thickness(0.65),
			CornerRadius = new CornerRadius(12.0),
			Child = new ScrollViewer
			{
				Content = new Border
				{
					Padding = new Thickness(16.0),
					Child = stackPanel
				}
			}
		};
	}

	private static IBrush PictureBackground()
	{
		return new LinearGradientBrush
		{
			StartPoint = new RelativePoint(0.0, 0.0, RelativeUnit.Relative),
			EndPoint = new RelativePoint(1.0, 1.0, RelativeUnit.Relative),
			GradientStops = 
			{
				new GradientStop(Color.FromArgb(byte.MaxValue, 58, 20, 22), 0.0),
				new GradientStop(Color.FromArgb(byte.MaxValue, 20, 9, 13), 1.0)
			}
		};
	}

	private Control PictureIcon(InstalledMod mod, double size)
	{
		Geometry geometry;
		if (mod.Error != null)
		{
			geometry = Icons.Warning;
		}
		else
		{
			geometry = ((mod.Source == ModSource.WorkingFolder) ? Icons.Folder : Icons.Puzzle);
		}
		IBrush brush2;
		if (mod.Error == null)
		{
			IBrush brush = new SolidColorBrush(Color.FromArgb(150, byte.MaxValue, 145, 91));
			brush2 = brush;
		}
		else
		{
			brush2 = ErrorBrush;
		}
		return IconPath(geometry, size, brush2);
	}

	private Control Picture(InstalledMod mod, double width, double height)
	{
		Border border = new Border
		{
			Width = width,
			Height = height,
			CornerRadius = new CornerRadius(8.0),
			ClipToBounds = true,
			Background = PictureBackground()
		};
		Bitmap bitmap = Preview(mod);
		border.Child = ((bitmap != null) ? new Image
		{
			Source = bitmap,
			Stretch = Stretch.Uniform,
			Margin = new Thickness(6.0)
		} : PictureIcon(mod, Math.Min(width, height) * 0.32));
		if (border.Child is Avalonia.Controls.Shapes.Path path)
		{
			path.HorizontalAlignment = HorizontalAlignment.Center;
		}
		return border;
	}

	private Control Face(InstalledMod mod, double size)
	{
		Border border = new Border
		{
			Width = size,
			Height = size,
			CornerRadius = new CornerRadius(8.0),
			ClipToBounds = true,
			Background = PictureBackground()
		};
		IImage image = FaceOf(mod);
		border.Child = ((image != null) ? new Image
		{
			Source = image,
			Stretch = Stretch.UniformToFill
		} : PictureIcon(mod, size * 0.5));
		if (border.Child is Avalonia.Controls.Shapes.Path path)
		{
			path.HorizontalAlignment = HorizontalAlignment.Center;
		}
		return border;
	}

	private IImage? FaceOf(InstalledMod mod)
	{
		byte[] array = mod.Info?.Preview;
		if (array == null)
		{
			return null;
		}
		string key = $"{mod.Path}|{array.Length}|{(File.Exists(mod.Path) ? File.GetLastWriteTimeUtc(mod.Path).Ticks : 0)}";
		if (faces.TryGetValue(key, out IImage value))
		{
			return value;
		}
		IImage image = null;
		try
		{
			image = FaceCrop(array);
		}
		catch (Exception)
		{
		}
		return faces[key] = image;
	}

	private static IImage? FaceCrop(byte[] bytes)
	{
		using MemoryStream stream = new MemoryStream(bytes);
		Bitmap bitmap = Bitmap.DecodeToWidth(stream, 256);
		int width = bitmap.PixelSize.Width;
		int height = bitmap.PixelSize.Height;
		int num = width;
		PixelFormat? format = bitmap.Format;
		if (format.HasValue && format.GetValueOrDefault().BitsPerPixel != 32)
		{
			return bitmap;
		}
		int stride = num * 4;
		byte[] pixels = new byte[stride * height];
		GCHandle gCHandle = GCHandle.Alloc(pixels, GCHandleType.Pinned);
		try
		{
			bitmap.CopyPixels(new PixelRect(0, 0, num, height), gCHandle.AddrOfPinnedObject(), pixels.Length, stride);
		}
		finally
		{
			gCHandle.Free();
		}
		int num2 = -1;
		int num3 = -1;
		for (int i = 0; i < height; i++)
		{
			for (int j = 0; j < num; j += 2)
			{
				if (Solid(j, i))
				{
					if (num2 < 0)
					{
						num2 = i;
					}
					num3 = i;
					break;
				}
			}
		}
		if (num2 < 0)
		{
			return bitmap;
		}
		if (Solid(0, 0) && Solid(num - 1, 0) && Solid(0, height - 1) && Solid(num - 1, height - 1))
		{
			return bitmap;
		}
		int num4 = Math.Clamp((int)((double)(num3 - num2 + 1) * 0.26), 24, Math.Min(num, height));
		long num5 = 0L;
		long num6 = 0L;
		for (int k = num2; k < Math.Min(height, num2 + num4); k++)
		{
			for (int l = 0; l < num; l++)
			{
				if (Solid(l, k))
				{
					num5 += l;
					num6++;
				}
			}
		}
		int x = Math.Clamp((int)((num6 > 0) ? (num5 / num6) : (num / 2)) - num4 / 2, 0, num - num4);
		int y = Math.Clamp(num2 - num4 / 12, 0, height - num4);
		return new CroppedBitmap(bitmap, new PixelRect(x, y, num4, num4));
		bool Solid(int num8, int num7)
		{
			return pixels[num7 * stride + num8 * 4 + 3] > 40;
		}
	}

	private static IBrush RowBrush(int index)
	{
		if (index % 2 != 0)
		{
			return new SolidColorBrush(Color.FromArgb(40, byte.MaxValue, byte.MaxValue, byte.MaxValue));
		}
		return Brushes.Transparent;
	}

	private static Control IssueLine(IdIssue issue)
	{
		IBrush brush = issue.Level switch
		{
			IssueLevel.Error => ErrorBrush, 
			IssueLevel.Warning => WarningBrush, 
			_ => MutedBrush, 
		};
		Grid grid = new Grid
		{
			ColumnDefinitions = 
			{
				new ColumnDefinition(new GridLength(20.0)),
				new ColumnDefinition(GridLength.Star)
			}
		};
		Avalonia.Controls.Shapes.Path path = IconPath((issue.Level == IssueLevel.Note) ? Icons.Info : Icons.Warning, 13.0, brush);
		path.VerticalAlignment = VerticalAlignment.Top;
		path.Margin = new Thickness(0.0, 2.0, 0.0, 0.0);
		grid.Children.Add(path);
		TextBlock textBlock = new TextBlock
		{
			Text = issue.Text,
			FontSize = 12.0,
			Foreground = brush,
			TextWrapping = TextWrapping.Wrap
		};
		Grid.SetColumn(textBlock, 1);
		grid.Children.Add(textBlock);
		return grid;
	}

	private async Task AddClicked()
	{
		if (game != null)
		{
			List<string> list = (await StorageProvider.OpenFilePickerAsync(new FilePickerOpenOptions
			{
				Title = "Add a Raging Blast 2 mod",
				AllowMultiple = true,
				FileTypeFilter = new _003C_003Ez__ReadOnlySingleElementList<FilePickerFileType>(new FilePickerFileType("Raging Blast 2 mod")
				{
					Patterns = new _003C_003Ez__ReadOnlyArray<string>(new string[4] { "*.rb2mod", "*.zip", "*.7z", "*.rar" })
				})
			})).Select((IStorageFile f) => f.TryGetLocalPath()).OfType<string>().ToList();
			if (list.Count > 0)
			{
				await InstallAny(list);
			}
		}
	}

	private async Task<int> InstallFiles(IReadOnlyList<string> files, (GbMod Mod, GbFile File)? source = null, IReadOnlyCollection<InstalledMod>? replacing = null, bool ask = true)
	{
		if (game == null || library == null)
		{
			SetStatus("Choose the game folder first.", WarningBrush);
			return 0;
		}
		int count = 0;
		foreach (string file in files)
		{
			ModInfo info;
			List<InstallStep> steps;
			try
			{
				info = Rb2ModFile.Read(file);
				steps = ModActions.Plan(library, info, replacing);
			}
			catch (Exception ex) when ((ex is InvalidDataException || ex is IOException || ex is UnauthorizedAccessException || ex is JsonException) ? true : false)
			{
				await ShowMessage("Not installed", System.IO.Path.GetFileName(file) + " is not a mod the game can use.\n\n" + ex.Message);
				continue;
			}
			StackPanel stackPanel = new StackPanel
			{
				Spacing = 10.0
			};
			Grid grid = new Grid();
			grid.ColumnDefinitions.Add(new ColumnDefinition(GridLength.Auto));
			grid.ColumnDefinitions.Add(new ColumnDefinition(GridLength.Star));
			grid.Children.Add(Picture(new InstalledMod
			{
				Path = file,
				Source = ModSource.Package,
				Enabled = true,
				Info = info
			}, 130.0, 130.0));
			StackPanel stackPanel2 = new StackPanel
			{
				Spacing = 3.0,
				Margin = new Thickness(14.0, 0.0, 0.0, 0.0),
				VerticalAlignment = VerticalAlignment.Center
			};
			stackPanel2.Children.Add(new TextBlock
			{
				Text = info.Name,
				FontSize = 18.0,
				FontWeight = FontWeight.DemiBold,
				TextWrapping = TextWrapping.Wrap
			});
			if (info.Author.Length > 0 || info.Version.Length > 0)
			{
				stackPanel2.Children.Add(Text(string.Join("  ·  ", new string[2]
				{
					(info.Author.Length > 0) ? ("by " + info.Author) : "",
					(info.Version.Length > 0) ? ("version " + info.Version) : ""
				}.Where((string s) => s.Length > 0)), 13.0, MutedBrush));
			}
			if (info.Description.Length > 0)
			{
				stackPanel2.Children.Add(new TextBlock
				{
					Text = ((info.Description.Length > 240) ? (info.Description.Substring(0, 240) + "…") : info.Description),
					FontSize = 12.0,
					Opacity = 0.75,
					TextWrapping = TextWrapping.Wrap
				});
			}
			Grid.SetColumn(stackPanel2, 1);
			grid.Children.Add(stackPanel2);
			stackPanel.Children.Add(grid);
			foreach (InstallStep item in steps)
			{
				StackPanel stackPanel3 = new StackPanel
				{
					Orientation = Orientation.Horizontal,
					Spacing = 8.0
				};
				stackPanel3.Children.Add(IconPath(item.Moves ? Icons.Hash : Icons.Check, 14.0, item.Moves ? AccentHotBrush : SuccessBrush));
				Controls children = stackPanel3.Children;
				TextBlock textBlock = new TextBlock
				{
					Text = item.Package.Name + ": " + item.Note,
					FontSize = 13.0
				};
				IBrush foreground;
				if (!item.Moves)
				{
					IBrush white = Brushes.White;
					foreground = white;
				}
				else
				{
					foreground = AccentHotBrush;
				}
				textBlock.Foreground = foreground;
				textBlock.TextWrapping = TextWrapping.Wrap;
				textBlock.MaxWidth = 560.0;
				children.Add(textBlock);
				stackPanel.Children.Add(stackPanel3);
			}
			foreach (PackageInfo item2 in info.Packages.Where((PackageInfo p) => p.Kind != "character"))
			{
				stackPanel.Children.Add(Text((item2.Kind == "maps") ? "Adds stages." : "Replaces some of the game's files.", 13.0, null));
			}
			if (library.Mods.Any((InstalledMod m) => m.Source == ModSource.Package && string.Equals(System.IO.Path.GetFileName(m.Path), info.FileName, StringComparison.OrdinalIgnoreCase)))
			{
				stackPanel.Children.Add(Text("Replaces the installed " + info.FileName + " (the old one is kept in Mods\\Removed).", 12.0, MutedBrush));
			}
			bool flag = ask;
			if (flag)
			{
				flag = !(await ShowDialog("Install Mod", stackPanel, "Install", Icons.Download));
			}
			if (flag)
			{
				continue;
			}
			string installedPath = "";
			List<string> list = await RunBusy("Installing " + info.Name + "…", () =>
			{
				List<string> result = ModActions.Install(library, file, steps, out string installed);
				installedPath = installed;
				return result;
			});
			if (list == null)
			{
				continue;
			}
			count++;
			if (source.HasValue)
			{
				(GbMod, GbFile) valueOrDefault = source.GetValueOrDefault();
				if (installedPath.Length > 0)
				{
					try
					{
						ModDownloads.Record(game, System.IO.Path.GetFileName(installedPath), info.Name, valueOrDefault.Item1, valueOrDefault.Item2);
					}
					catch (IOException)
					{
					}
				}
			}
			foreach (InstalledMod item3 in replacing ?? Array.Empty<InstalledMod>())
			{
				if (!string.Equals(item3.Path, installedPath, StringComparison.OrdinalIgnoreCase) && File.Exists(item3.Path))
				{
					try
					{
						ModActions.Remove(game, item3);
					}
					catch (Exception ex3) when ((ex3 is IOException || ex3 is InvalidOperationException || ex3 is UnauthorizedAccessException) ? true : false)
					{
						SetStatus("Couldn't take out the older " + System.IO.Path.GetFileName(item3.Path) + ": " + ex3.Message, WarningBrush);
					}
				}
			}
			Refresh();
			selected = library.Mods.FirstOrDefault((InstalledMod m) => m.Source == ModSource.Package && m.Enabled && m.Name == info.Name) ?? selected;
			RebuildInstalled();
			SetStatus(string.Join("  ", list), SuccessBrush);
		}
		return count;
	}

	private async Task AddFolderClicked()
	{
		if (game != null)
		{
			List<string> list = (await StorageProvider.OpenFolderPickerAsync(new FolderPickerOpenOptions
			{
				Title = "Add a mod folder",
				AllowMultiple = true
			})).Select((IStorageFolder f) => f.TryGetLocalPath()).OfType<string>().ToList();
			if (list.Count > 0)
			{
				await InstallAny(list);
			}
		}
	}

	private async Task InstallAny(IReadOnlyList<string> paths)
	{
		List<string> folders = paths.Where(Directory.Exists).ToList();
		List<string> packages = (from p in paths.Except(folders)
			where p.EndsWith(".rb2mod", StringComparison.OrdinalIgnoreCase)
			select p).ToList();
		if (packages.Count > 0)
		{
			await InstallFiles(packages);
		}
		foreach (string item in paths.Except(folders).Except(packages))
		{
			await InstallArchive(item, ReplaceMods.FolderName(System.IO.Path.GetFileNameWithoutExtension(item)));
		}
		foreach (string item2 in folders)
		{
			await InstallFolder(item2);
		}
	}

	private async Task InstallFolder(string folder)
	{
		if (game == null || library == null)
		{
			SetStatus("Choose the game folder first.", WarningBrush);
			return;
		}
		string full = System.IO.Path.GetFullPath(folder).TrimEnd(new char[2] { '\\', '/' });
		if (full.StartsWith(System.IO.Path.GetFullPath(game.Root).TrimEnd(new char[2] { '\\', '/' }), StringComparison.OrdinalIgnoreCase))
		{
			await ShowMessage("Already in the game folder", "This folder is inside the game's own folder. Pick a mod folder from somewhere else (Downloads, a PS3 mods folder…).");
			return;
		}
		string name = ReplaceMods.LocalFolderName(game, full);
		List<string> packages = null;
		List<string> archives = null;
		ReplaceScan scan = null;
		if (await RunBusy("Reading the folder…", () =>
		{
			packages = Directory.EnumerateFiles(full, "*.rb2mod", SearchOption.AllDirectories).ToList();
			archives = (from p in Directory.EnumerateFiles(full, "*", SearchOption.AllDirectories)
				where Enumerable.Contains(GameBananaClient.Archives, System.IO.Path.GetExtension(p).ToLowerInvariant())
				select p).ToList();
			scan = ReplaceMods.Scan(full, name, prefixGeneric: true);
			return "";
		}) == null)
		{
			return;
		}
		if (packages.Count > 0)
		{
			await InstallFiles(packages);
		}
		foreach (string item in archives)
		{
			await InstallArchive(item, ReplaceMods.FolderName(System.IO.Path.GetFileNameWithoutExtension(item)));
		}
		if (scan.Units.Count > 0 || (packages.Count == 0 && archives.Count == 0))
		{
			await InstallReplace(scan, null, null);
		}
	}

	private async Task SetEnabledClicked(InstalledMod mod, bool enabled)
	{
		if (game == null)
		{
			return;
		}
		GameInstall game0 = game;
		string path = await RunBusy(enabled ? "Turning on…" : "Turning off…", () =>
		{
			if ((object)mod.Replacement == null)
			{
				return ModActions.SetEnabled(game0, mod, enabled);
			}
			if (game0.GameRunning())
			{
				throw new InvalidOperationException("Close the game first: it is using the mods.");
			}
			return ReplaceMods.SetEnabled(game0, mod.Replacement, enabled);
		});
		Refresh();
		if (path == null)
		{
			return;
		}
		selected = library?.Mods.FirstOrDefault((InstalledMod m) => string.Equals(m.Path, path, StringComparison.OrdinalIgnoreCase)) ?? selected;
		RebuildInstalled();
		MainWindow mainWindow = this;
		string text;
		if (!enabled)
		{
			text = mod.Name + " is off: the game doesn't load it (it waits in " + (((object)mod.Replacement == null) ? "Mods\\Disabled" : "ModManager\\Disabled") + ").";
		}
		else
		{
			string name = mod.Name;
			InstalledMod installedMod = selected;
			text = name + " is on." + ((installedMod != null && (object)installedMod.Replacement != null && ClashesOf(installedMod).Count > 0) ? (" It shares files with " + string.Join(", ", from c in ClashesOf(installedMod)
				select c.Other.Name) + ": the game loads neither copy.") : "");
		}
		mainWindow.SetStatus(text, MutedBrush);
	}

	private async Task RemoveClicked(InstalledMod mod)
	{
		if (game == null)
		{
			return;
		}
		TextBlock body = new TextBlock
		{
			Text = mod.Name + " is taken out of the game. It is kept in " + (((object)mod.Replacement == null) ? "Mods\\Removed" : "Modloader\\ModManager\\Removed") + ": delete it there when you are sure.",
			TextWrapping = TextWrapping.Wrap,
			FontSize = 14.0,
			MaxWidth = 560.0
		};
		if (!(await ShowDialog("Remove Mod", body, "Remove", Icons.Trash, danger: true)))
		{
			return;
		}
		GameInstall game0 = game;
		string text = await RunBusy("Removing…", () =>
		{
			if ((object)mod.Replacement == null)
			{
				return ModActions.Remove(game0, mod);
			}
			if (game0.GameRunning())
			{
				throw new InvalidOperationException("Close the game first: it is using the mods.");
			}
			return ReplaceMods.Remove(game0, mod.Replacement);
		});
		if (selected == mod)
		{
			selected = null;
		}
		Refresh();
		if (text != null)
		{
			SetStatus($"{mod.Name} removed (kept as {System.IO.Path.GetFileName(text)} in {System.IO.Path.GetFileName(System.IO.Path.GetDirectoryName(text))}).", MutedBrush);
		}
	}

	private async Task ChangeIdClicked(InstalledMod mod, PackageInfo package)
	{
		if (game == null || library == null)
		{
			return;
		}
		HashSet<int> used = CharacterIds.Used(library, mod, package.Folder);
		int forms = package.Forms.Count;
		HashSet<int> hashSet = new HashSet<int>();
		foreach (int item2 in used)
		{
			hashSet.Add(item2);
		}
		foreach (int item3 in package.Forms.Select((FormInfo f) => f.Id))
		{
			hashSet.Add(item3);
		}
		int suggestion = CharacterIds.FreeStart(hashSet, package);
		TextBox box = new TextBox
		{
			Text = suggestion.ToString(),
			Width = 110.0,
			FontSize = 16.0,
			MaxLength = 4
		};
		TextBlock check = new TextBlock
		{
			FontSize = 13.0,
			TextWrapping = TextWrapping.Wrap,
			MaxWidth = 560.0
		};
		Button confirm = DialogButton("Change ID", Icons.Edit, primary: true);
		box.TextChanged += (object? _, TextChangedEventArgs _) =>
		{
			Validate();
		};
		StackPanel stackPanel = new StackPanel
		{
			Spacing = 12.0
		};
		stackPanel.Children.Add(new TextBlock
		{
			Text = package.Name + " uses " + ((forms == 1) ? $"ID {package.Id}" : $"IDs {CharacterIds.Span(package)} ({forms} forms)") + ". Pick its new first ID:",
			TextWrapping = TextWrapping.Wrap,
			FontSize = 14.0,
			MaxWidth = 560.0
		});
		StackPanel stackPanel2 = new StackPanel
		{
			Orientation = Orientation.Horizontal,
			Spacing = 10.0
		};
		stackPanel2.Children.Add(box);
		Button item = SmallButton($"First free: {suggestion}", Icons.Check, (object? _, RoutedEventArgs _) =>
		{
			box.Text = suggestion.ToString();
		});
		stackPanel2.Children.Add(item);
		stackPanel.Children.Add(stackPanel2);
		stackPanel.Children.Add(check);
		stackPanel.Children.Add(new TextBlock
		{
			Text = "Its forms, Character Select pictures and transformations move with it. The old file is kept in Mods\\Removed.",
			FontSize = 12.0,
			Opacity = 0.6,
			TextWrapping = TextWrapping.Wrap,
			MaxWidth = 560.0
		});
		Validate();
		Dispatcher.UIThread.Post(() =>
		{
			box.Focus();
			box.SelectAll();
		}, DispatcherPriority.Input);
		if (!(await ShowDialog("Change Character ID", stackPanel, confirm)))
		{
			return;
		}
		int? num = Parsed();
		if (!num.HasValue)
		{
			return;
		}
		int to = num.GetValueOrDefault();
		string path = await RunBusy($"Moving {package.Name} to {to}…", () => ModActions.ChangeId(game, mod.Path, package.Folder, to));
		Refresh();
		if (path != null)
		{
			selected = library?.Mods.FirstOrDefault((InstalledMod m) => string.Equals(m.Path, path, StringComparison.OrdinalIgnoreCase)) ?? selected;
			RebuildInstalled();
			SetStatus(package.Name + " now uses " + ((forms == 1) ? $"ID {to}" : ("IDs " + Moved(package, to))) + ".", SuccessBrush);
		}
		int? Parsed()
		{
			if (!int.TryParse(box.Text?.Trim(), out var result))
			{
				return null;
			}
			return result;
		}
		void Validate()
		{
			int? num2 = Parsed();
			bool isEnabled = false;
			List<int> source = ((!num2.HasValue) ? new List<int>() : CharacterIds.Shifted(package, num2.Value));
			string text;
			if (num2.HasValue)
			{
				text = ((forms == 1) ? $"ID {num2} is" : ("IDs " + Moved(package, num2.Value) + " are"));
			}
			else
			{
				text = "";
			}
			IBrush foreground;
			string text2;
			if (!num2.HasValue)
			{
				foreground = WarningBrush;
				text2 = "Type a number.";
			}
			else if (num2 == package.Id)
			{
				foreground = MutedBrush;
				text2 = "That is its ID now.";
			}
			else if (source.Min() < 101)
			{
				foreground = ErrorBrush;
				text2 = "0..100 are Raging Blast 2's own characters: use 101 or more.";
			}
			else
			{
				int taken = source.FirstOrDefault(used.Contains);
				if (taken != 0)
				{
					CharacterSlot characterSlot = map.FirstOrDefault((CharacterSlot s) => s.Package.Forms.Any((FormInfo f) => f.Id == taken) && (s.Owner != mod || !(s.Package == package)));
					string text3 = $"ID {taken} is taken{(((object)characterSlot == null) ? "" : (" by " + characterSlot.Package.Name))}.";
					foreground = ErrorBrush;
					text2 = text3;
				}
				else
				{
					isEnabled = true;
					if (source.Max() <= 255)
					{
						string text4 = text + " free.";
						IBrush successBrush = SuccessBrush;
						foreground = successBrush;
						text2 = text4;
					}
					else
					{
						string text5 = text + " free, but past 255: no other character can transform into it.";
						IBrush successBrush = WarningBrush;
						foreground = successBrush;
						text2 = text5;
					}
				}
			}
			check.Text = text2;
			check.Foreground = foreground;
			confirm.IsEnabled = isEnabled;
		}
	}

	private static string Moved(PackageInfo package, int start)
	{
		return CharacterIds.Span(package with
		{
			Id = start,
			Forms = package.Forms.Select((FormInfo f) => f with
			{
				Id = f.Id - package.Id + start
			}).ToList()
		});
	}

	private async Task ChooseGameClicked()
	{
		string text = (await StorageProvider.OpenFolderPickerAsync(new FolderPickerOpenOptions
		{
			Title = "The Raging Blast 2 folder"
		})).FirstOrDefault()?.TryGetLocalPath();
		if (text != null)
		{
			GameInstall gameInstall = new GameInstall(text);
			if (!gameInstall.Valid)
			{
				await ShowMessage("Not the game folder", text + " has no game program and no Modloader folder.");
				return;
			}
			game = gameInstall;
			Refresh();
		}
	}

	private async Task PlayClicked()
	{
		if (game == null || gameRunning)
		{
			return;
		}
		string text = System.IO.Path.Combine(game.Root, "Raging Blast 2.exe");
		bool native = NativeGame.Program(game.Root) != null;
		if (native || File.Exists(text))
		{
			try
			{
				Process.Start(native ? NativeGame.Start(game.Root) : HostShell.WindowsProgram(text, game.Root))?.Dispose();
				SetStatus("Starting Raging Blast 2…", MutedBrush);
				return;
			}
			catch (Exception ex) when ((ex is Win32Exception || ex is IOException || ex is InvalidOperationException) ? true : false)
			{
				await ShowMessage("Unable to start the game", ex.Message);
				return;
			}
		}
		await ShowMessage("Game not found", "The game program is not in " + game.Root + ".");
	}

	private void OpenModsFolder()
	{
		if (game != null)
		{
			Directory.CreateDirectory(game.Mods);
			ShowInFolder(game.Mods);
		}
	}

	private static void ShowInFolder(string path)
	{
		Open(HostShell.ShowPath(path));
	}

	private static void OpenUrl(string url)
	{
		if (!url.StartsWith("https://", StringComparison.OrdinalIgnoreCase))
		{
			return;
		}
		try
		{
			Process.Start(new ProcessStartInfo(url)
			{
				UseShellExecute = true
			})?.Dispose();
		}
		catch (Exception ex) when ((ex is Win32Exception || ex is InvalidOperationException) ? true : false)
		{
		}
	}

	private static void Open(ProcessStartInfo info)
	{
		try
		{
			Process.Start(info)?.Dispose();
		}
		catch (Exception ex) when ((ex is Win32Exception || ex is InvalidOperationException) ? true : false)
		{
		}
	}

	private async Task<T?> RunBusy<T>(string text, Func<T> work) where T : class
	{
		Border item = new Border
		{
			HorizontalAlignment = HorizontalAlignment.Center,
			VerticalAlignment = VerticalAlignment.Center,
			Background = new SolidColorBrush(Color.FromArgb(byte.MaxValue, 25, 9, 14)),
			BorderBrush = new SolidColorBrush(Color.FromArgb(70, 241, 84, 50)),
			BorderThickness = new Thickness(0.65),
			CornerRadius = new CornerRadius(10.0),
			Padding = new Thickness(28.0, 22.0),
			MinWidth = 360.0,
			Child = new StackPanel
			{
				Spacing = 14.0,
				Children = 
				{
					(Control)new TextBlock
					{
						Text = text,
						FontSize = 15.0,
						FontWeight = FontWeight.DemiBold
					},
					(Control)new ProgressBar
					{
						IsIndeterminate = true,
						Height = 5.0,
						Foreground = AccentBrush,
						Background = new SolidColorBrush(Color.FromArgb(50, byte.MaxValue, byte.MaxValue, byte.MaxValue))
					}
				}
			}
		};
		overlay.Children.Clear();
		overlay.Children.Add(item);
		overlay.IsVisible = true;
		string failure = null;
		T result = null;
		try
		{
			result = await Task.Run(work);
		}
		catch (Exception ex) when ((ex is InvalidOperationException || ex is InvalidDataException || ex is IOException || ex is UnauthorizedAccessException || ex is JsonException) ? true : false)
		{
			failure = ex.Message;
		}
		overlay.IsVisible = false;
		overlay.Children.Clear();
		if (failure != null)
		{
			await ShowMessage("Could not finish", failure);
		}
		return result;
	}

	private Task ShowMessage(string title, string message)
	{
		return ShowDialog(title, new TextBlock
		{
			Text = message,
			TextWrapping = TextWrapping.Wrap,
			FontSize = 14.0,
			MaxWidth = 560.0
		}, null);
	}

	private Task<bool> ShowDialog(string title, Control body, string confirm, Geometry icon, bool danger = false)
	{
		return ShowDialog(title, body, DialogButton(confirm, icon, primary: true, danger));
	}

	private Task<bool> ShowDialog(string title, Control body, Button? confirm)
	{
		dialogResult?.TrySetResult(result: false);
		TaskCompletionSource<bool> taskCompletionSource = (dialogResult = new TaskCompletionSource<bool>());
		Button cancel = DialogButton((confirm == null) ? "Close" : "Cancel", null, primary: false);
		cancel.Click += (object? _, RoutedEventArgs _) =>
		{
			CloseDialog(confirmed: false);
		};
		if (confirm != null)
		{
			confirm.Click += (object? _, RoutedEventArgs _) =>
			{
				CloseDialog(confirmed: true);
			};
		}
		StackPanel stackPanel = new StackPanel
		{
			Orientation = Orientation.Horizontal,
			Spacing = 10.0,
			HorizontalAlignment = HorizontalAlignment.Right
		};
		stackPanel.Children.Add(cancel);
		if (confirm != null)
		{
			stackPanel.Children.Add(confirm);
		}
		StackPanel stackPanel2 = new StackPanel();
		stackPanel2.Children.Add(new TextBlock
		{
			Text = title,
			FontSize = 20.0,
			FontWeight = FontWeight.DemiBold,
			Margin = new Thickness(24.0, 20.0, 24.0, 10.0)
		});
		stackPanel2.Children.Add(new Border
		{
			Padding = new Thickness(24.0, 4.0, 24.0, 22.0),
			Child = body
		});
		stackPanel2.Children.Add(new Border
		{
			Background = new SolidColorBrush(Color.FromArgb(byte.MaxValue, 34, 13, 19)),
			Padding = new Thickness(24.0, 16.0),
			CornerRadius = new CornerRadius(0.0, 0.0, 10.0, 10.0),
			Child = stackPanel
		});
		Border child = new Border
		{
			MinWidth = 560.0,
			MaxWidth = 660.0,
			HorizontalAlignment = HorizontalAlignment.Center,
			VerticalAlignment = VerticalAlignment.Center,
			Background = new SolidColorBrush(Color.FromArgb(byte.MaxValue, 25, 9, 14)),
			BorderBrush = new SolidColorBrush(Color.FromArgb(70, 241, 84, 50)),
			BorderThickness = new Thickness(0.65),
			CornerRadius = new CornerRadius(10.0),
			Child = stackPanel2
		};
		overlay.Children.Clear();
		overlay.Children.Add(new Viewbox
		{
			Stretch = Stretch.Uniform,
			StretchDirection = StretchDirection.DownOnly,
			Child = child
		});
		overlay.IsVisible = true;
		if (body.GetLogicalDescendants().OfType<TextBox>().FirstOrDefault() == null)
		{
			Dispatcher.UIThread.Post(() =>
			{
				(confirm ?? cancel).Focus(NavigationMethod.Directional);
			});
		}
		return taskCompletionSource.Task;
	}

	private void CloseDialog(bool confirmed)
	{
		overlay.IsVisible = false;
		overlay.Children.Clear();
		TaskCompletionSource<bool>? taskCompletionSource = dialogResult;
		dialogResult = null;
		taskCompletionSource?.TrySetResult(confirmed);
	}

	private void OnKeyDown(object? sender, KeyEventArgs e)
	{
		if (dialogResult != null)
		{
			if (e.Key == Key.Escape)
			{
				CloseDialog(confirmed: false);
				e.Handled = true;
			}
		}
		else if (!overlay.IsVisible)
		{
			if (e.Key == Key.F5)
			{
				Refresh();
				e.Handled = true;
			}
			else if (e.Key == Key.O && e.KeyModifiers.HasFlag(KeyModifiers.Control))
			{
				AddClicked();
				e.Handled = true;
			}
		}
	}

	public Task PrepareForPreview(string target)
	{
		switch (target)
		{
		case "ids":
			ShowPage("ids");
			break;
		case "browse":
			ShowPage("browse");
			return Task.Delay(9000);
		case "open":
			if (Program.OpenFiles.Count > 0)
			{
				InstallAny(Program.OpenFiles);
			}
			return Task.Delay(4000);
		case "replace":
			selected = library?.Mods.FirstOrDefault((InstalledMod m) => m.Source == ModSource.Replace && ClashesOf(m).Count > 0) ?? selected;
			RebuildInstalled();
			break;
		case "updates":
			selected = library?.Mods.FirstOrDefault((InstalledMod m) => m.Name.StartsWith("Vegito")) ?? selected;
			return CheckUpdates(manual: true);
		case "oneclick":
		{
			string oneClickLink = Program.OneClickLink;
			if (oneClickLink != null)
			{
				OneClickInstall(oneClickLink);
				return Task.Delay(9000);
			}
			break;
		}
		case "browse-all":
			browseOther.IsChecked = true;
			ShowPage("browse");
			return Task.Delay(9000);
		case "organize":
			ShowPage("ids");
			OrganizeClicked();
			break;
		case "install":
		{
			InstalledMod installedMod2 = library?.Mods.FirstOrDefault((InstalledMod m) => m.Source == ModSource.Package && m.Error == null);
			if (installedMod2 != null)
			{
				InstallFiles(new _003C_003Ez__ReadOnlySingleElementList<string>(installedMod2.Path));
			}
			break;
		}
		case "change":
		{
			InstalledMod installedMod = library?.Mods.FirstOrDefault((InstalledMod m) => m.Source == ModSource.Package && m.Packages.Any((PackageInfo p) => p.Kind == "character" && !p.RetailEdit));
			if (installedMod != null)
			{
				ChangeIdClicked(installedMod, installedMod.Packages.First((PackageInfo p) => p.Kind == "character" && !p.RetailEdit));
			}
			break;
		}
		}
		return Task.CompletedTask;
	}

	private static TextBlock Text(string text, double size, IBrush? brush, bool bold = false)
	{
		TextBlock textBlock = new TextBlock
		{
			Text = text,
			FontSize = size,
			TextWrapping = TextWrapping.Wrap,
			VerticalAlignment = VerticalAlignment.Center
		};
		if (brush != null)
		{
			textBlock.Foreground = brush;
		}
		if (bold)
		{
			textBlock.FontWeight = FontWeight.DemiBold;
		}
		return textBlock;
	}

	private static Border Chip(string text, IBrush? brush)
	{
		return new Border
		{
			Background = ChipBrush,
			CornerRadius = new CornerRadius(6.0),
			Padding = new Thickness(8.0, 3.0),
			Margin = new Thickness(0.0, 0.0, 6.0, 4.0),
			BorderBrush = (brush ?? Brushes.Transparent),
			BorderThickness = new Thickness((brush == null) ? 0.0 : 0.8),
			Child = new TextBlock
			{
				Text = text,
				FontSize = 11.5,
				Foreground = (brush ?? new SolidColorBrush(Color.FromArgb(220, byte.MaxValue, byte.MaxValue, byte.MaxValue)))
			}
		};
	}

	private static Avalonia.Controls.Shapes.Path IconPath(Geometry geometry, double size, IBrush brush)
	{
		return new Avalonia.Controls.Shapes.Path
		{
			Data = geometry,
			Width = size,
			Height = size,
			Stretch = Stretch.Uniform,
			Stroke = brush,
			StrokeThickness = 1.6,
			StrokeLineCap = PenLineCap.Round,
			StrokeJoin = PenLineJoin.Round,
			VerticalAlignment = VerticalAlignment.Center
		};
	}

	private static StackPanel ButtonContent(Geometry? icon, string text, double size)
	{
		StackPanel stackPanel = new StackPanel
		{
			Orientation = Orientation.Horizontal,
			Spacing = 8.0,
			VerticalAlignment = VerticalAlignment.Center
		};
		if (icon != null)
		{
			stackPanel.Children.Add(IconPath(icon, size, Brushes.White));
		}
		if (text.Length > 0)
		{
			stackPanel.Children.Add(new TextBlock
			{
				Text = text,
				VerticalAlignment = VerticalAlignment.Center
			});
		}
		return stackPanel;
	}

	private static Button GhostButton(string text, Geometry icon, EventHandler<RoutedEventArgs> click)
	{
		Button button = new Button();
		button.Content = ButtonContent(icon, text, 16.0);
		button.Height = 42.0;
		button.Padding = new Thickness(14.0, 8.0);
		button.Background = new SolidColorBrush(Color.FromArgb(155, 18, 12, 16));
		button.BorderBrush = new SolidColorBrush(Color.FromArgb(34, byte.MaxValue, byte.MaxValue, byte.MaxValue));
		button.BorderThickness = new Thickness(0.65);
		button.CornerRadius = new CornerRadius(10.0);
		button.HorizontalContentAlignment = HorizontalAlignment.Center;
		button.VerticalContentAlignment = VerticalAlignment.Center;
		button.Click += click;
		return button;
	}

	private static Button PrimaryButton(string text, Geometry icon, EventHandler<RoutedEventArgs> click)
	{
		LinearGradientBrush linearGradientBrush = new LinearGradientBrush
		{
			StartPoint = new RelativePoint(0.0, 0.5, RelativeUnit.Relative),
			EndPoint = new RelativePoint(1.0, 0.5, RelativeUnit.Relative),
			GradientStops = 
			{
				new GradientStop(Color.FromArgb(byte.MaxValue, 187, 40, 32), 0.0),
				new GradientStop(Color.FromArgb(byte.MaxValue, 244, 77, 42), 0.55),
				new GradientStop(Color.FromArgb(byte.MaxValue, byte.MaxValue, 126, 61), 1.0)
			}
		};
		Button button = new Button();
		button.Content = ButtonContent(icon, text, 16.0);
		button.Height = 42.0;
		button.Padding = new Thickness(18.0, 8.0);
		button.Background = linearGradientBrush;
		button.Foreground = Brushes.White;
		button.BorderThickness = new Thickness(0.0);
		button.CornerRadius = new CornerRadius(10.0);
		button.FontWeight = FontWeight.DemiBold;
		button.HorizontalContentAlignment = HorizontalAlignment.Center;
		button.VerticalContentAlignment = VerticalAlignment.Center;
		button.Resources["ButtonBackgroundPointerOver"] = linearGradientBrush;
		button.Resources["ButtonBackgroundPressed"] = linearGradientBrush;
		button.Click += click;
		return button;
	}

	private static Button SmallButton(string text, Geometry icon, EventHandler<RoutedEventArgs> click)
	{
		Button button = new Button();
		button.Content = ButtonContent(icon, text, 13.0);
		button.Height = 32.0;
		button.Padding = new Thickness(10.0, 4.0);
		button.FontSize = 12.5;
		button.Background = new SolidColorBrush(Color.FromArgb(200, 44, 22, 27));
		button.BorderBrush = new SolidColorBrush(Color.FromArgb(60, byte.MaxValue, 129, 90));
		button.BorderThickness = new Thickness(0.65);
		button.CornerRadius = new CornerRadius(8.0);
		button.VerticalAlignment = VerticalAlignment.Center;
		button.Click += click;
		return button;
	}

	private static Button DialogButton(string text, Geometry? icon, bool primary, bool danger = false)
	{
		Color color;
		if (danger)
		{
			color = Color.FromArgb(byte.MaxValue, 150, 34, 30);
		}
		else
		{
			color = (primary ? App.Accent : Color.FromArgb(byte.MaxValue, 48, 19, 25));
		}
		SolidColorBrush solidColorBrush = new SolidColorBrush(color);
		Button button = new Button
		{
			Content = ButtonContent(icon, text, 15.0),
			MinWidth = 130.0,
			Height = 36.0,
			CornerRadius = new CornerRadius(6.0),
			HorizontalContentAlignment = HorizontalAlignment.Center,
			Background = solidColorBrush,
			Foreground = Brushes.White,
			BorderBrush = new SolidColorBrush(Color.FromArgb(120, 241, 84, 50)),
			BorderThickness = new Thickness((!primary) ? 1 : 0),
			FontWeight = (primary ? FontWeight.DemiBold : FontWeight.Normal)
		};
		if (primary)
		{
			SolidColorBrush value = new SolidColorBrush(danger ? Color.FromArgb(byte.MaxValue, 180, 44, 38) : App.AccentHot);
			button.Resources["ButtonBackgroundPointerOver"] = value;
			button.Resources["ButtonBackgroundPressed"] = solidColorBrush;
		}
		return button;
	}

	private void StartOneClick()
	{
		if (Program.GameFolder == null)
		{
			GameInstall gameInstall = GameInstall.Find(AppContext.BaseDirectory);
			if (gameInstall != null && gameInstall.Valid)
			{
				OneClick.Register();
			}
		}
		OneClick.Listen((string link) =>
		{
			OneClickInstall(link);
		}, closing.Token);
		Closed += (object? _, EventArgs _) =>
		{
			closing.Cancel();
		};
	}

	private async Task OneClickInstall(string link)
	{
		if (WindowState == WindowState.Minimized)
		{
			WindowState = WindowState.Normal;
		}
		Activate();
		if (game == null)
		{
			await ShowMessage("Choose the game folder first", "The Mod Manager needs the Raging Blast 2 folder to install mods.");
			return;
		}
		(int, int)? tuple = OneClick.Parse(link);
		if (tuple.HasValue)
		{
			(int Mod, int File) target = tuple.GetValueOrDefault();
			SetStatus("Reading the mod on GameBanana…", MutedBrush);
			GbProfile profile;
			try
			{
				profile = await banana.Profile(target.Mod);
			}
			catch (Exception ex) when ((ex is HttpRequestException || ex is TaskCanceledException || ex is InvalidDataException || ex is JsonException) ? true : false)
			{
				await ShowMessage("Not installed", "Couldn't read the mod on GameBanana: " + ex.Message);
				return;
			}
			GbFile gbFile = profile.Files.FirstOrDefault((GbFile f) => f.Id == target.File);
			if ((object)gbFile == null)
			{
				await ShowMessage("Not installed", $"{profile.Mod.Name} has no file {target.File} any more on GameBanana.");
			}
			else if (!gbFile.Clean)
			{
				await ShowMessage("Not installed", "GameBanana's virus check flagged " + gbFile.Name + ".");
			}
			else if (await InstallFromBanana(profile.Mod, gbFile) > 0)
			{
				ShowPage("installed");
			}
		}
		else
		{
			await ShowMessage("Not a mod link", "This link isn't a GameBanana mod download:\n" + link);
		}
	}

	private void ReadReplaceClashes()
	{
		replaceClashes = ((library == null) ? new Dictionary<string, List<(ReplaceMod, List<string>)>>(StringComparer.OrdinalIgnoreCase) : ReplaceMods.Clashes(from m in library.Mods
			where (object)m.Replacement != null
			select m.Replacement));
	}

	private List<(ReplaceMod Other, List<string> Keys)> ClashesOf(InstalledMod mod)
	{
		if ((object)mod.Replacement == null || !replaceClashes.TryGetValue(mod.Path, out List<(ReplaceMod, List<string>)> value))
		{
			return new List<(ReplaceMod, List<string>)>();
		}
		return value;
	}

	private async Task<bool> ReplaceInstallable(GbFile file)
	{
		if (!file.IsArchive)
		{
			return false;
		}
		try
		{
			return ReplaceMods.HasAssets(await banana.ArchiveContents(file.Id));
		}
		catch (HttpRequestException)
		{
			return false;
		}
	}

	private async Task<int> InstallArchive(string archive, string name, (GbMod Mod, GbFile File)? source = null, IReadOnlyCollection<string>? replacing = null, IReadOnlyCollection<InstalledMod>? replacingPackages = null, bool ask = true)
	{
		if (game == null)
		{
			return 0;
		}
		string work = System.IO.Path.Combine(ModDownloads.Folder(game), $"x{Guid.NewGuid():N}".Substring(0, 13));
		try
		{
			List<string> rb2 = null;
			ReplaceScan scan = null;
			if (await RunBusy("Opening the archive…", () =>
			{
				try
				{
					rb2 = ModDownloads.ExtractRb2Mods(archive, System.IO.Path.Combine(work, "rb2mod"));
					return "";
				}
				catch (InvalidDataException)
				{
				}
				ReplaceMods.ExtractAll(archive, System.IO.Path.Combine(work, "all"));
				scan = ReplaceMods.Scan(System.IO.Path.Combine(work, "all"), name);
				return "";
			}) == null)
			{
				return 0;
			}
			if (rb2 != null)
			{
				return await InstallFiles(rb2, source, replacingPackages, ask);
			}
			return await InstallReplace(scan, source, replacing);
		}
		finally
		{
			try
			{
				if (Directory.Exists(work))
				{
					Directory.Delete(work, recursive: true);
				}
			}
			catch (Exception ex) when ((ex is IOException || ex is UnauthorizedAccessException) ? true : false)
			{
			}
		}
	}

	private async Task<int> InstallReplace(ReplaceScan scan, (GbMod Mod, GbFile File)? source, IReadOnlyCollection<string>? replacing)
	{
		if (game == null || library == null)
		{
			return 0;
		}
		if (scan.Units.Count == 0)
		{
			await ShowMessage("Nothing to install", "This mod has no file the game can load from a mod folder." + ((scan.Skipped.Count > 0) ? ("\n\n" + string.Join("\n", scan.Skipped.Take(8))) : ""));
			return 0;
		}
		List<ReplaceMod> installed = (from m in library.Mods
			where m.Replacement?.Enabled ?? false
			select m.Replacement into m
			where replacing == null || !replacing.Contains(m.Name, StringComparer.OrdinalIgnoreCase)
			select m).ToList();
		List<(ReplaceUnit Unit, CheckBox Box)> boxes = new List<(ReplaceUnit, CheckBox)>();
		StackPanel stackPanel = new StackPanel
		{
			Spacing = 10.0,
			MaxWidth = 600.0
		};
		stackPanel.Children.Add(new TextBlock
		{
			Text = "These files take the place of the game's own models while the mod is on. The game's files aren't touched: the mod gets its own folder in Modloader\\Characters and can be turned off or removed any time.",
			TextWrapping = TextWrapping.Wrap,
			FontSize = 13.0,
			Opacity = 0.8
		});
		StackPanel stackPanel2 = new StackPanel
		{
			Spacing = 6.0
		};
		TextBlock clashNote = new TextBlock
		{
			FontSize = 12.0,
			Foreground = WarningBrush,
			TextWrapping = TextWrapping.Wrap,
			IsVisible = false
		};
		CheckBox turnOff = new CheckBox
		{
			Content = "Turn off the installed mods that use the same files",
			FontSize = 13.0,
			IsChecked = true,
			IsVisible = false
		};
		Button confirm = DialogButton("Install", Icons.Download, primary: true);
		bool updating = false;
		foreach (ReplaceUnit unit in scan.Units)
		{
			bool value = ((replacing == null) ? (!boxes.Any(((ReplaceUnit Unit, CheckBox Box) b) => b.Box.IsChecked == true && b.Unit.Keys.Intersect(unit.Keys).Any())) : (replacing.Contains(unit.Name, StringComparer.OrdinalIgnoreCase) || (boxes.Count == 0 && !scan.Units.Any((ReplaceUnit u) => replacing.Contains(u.Name, StringComparer.OrdinalIgnoreCase)))));
			CheckBox box = new CheckBox
			{
				IsChecked = value,
				VerticalAlignment = VerticalAlignment.Center
			};
			StackPanel stackPanel3 = new StackPanel
			{
				Spacing = 1.0
			};
			stackPanel3.Children.Add(new TextBlock
			{
				Text = unit.Name,
				FontSize = 13.5,
				FontWeight = FontWeight.DemiBold,
				TextTrimming = TextTrimming.CharacterEllipsis
			});
			stackPanel3.Children.Add(Text($"Replaces {unit.Summary}  ·  {unit.Files.Count} file{((unit.Files.Count == 1) ? "" : "s")}", 12.0, MutedBrush));
			box.Content = stackPanel3;
			box.IsCheckedChanged += (object? _, RoutedEventArgs _) =>
			{
				if (!updating)
				{
					updating = true;
					if (box.IsChecked == true)
					{
						foreach (var item in boxes.Where(((ReplaceUnit Unit, CheckBox Box) b) => b.Box != box && b.Unit.Keys.Intersect(unit.Keys).Any()))
						{
							item.Box.IsChecked = false;
						}
					}
					updating = false;
					Update();
				}
			};
			boxes.Add((unit, box));
			stackPanel2.Children.Add(box);
		}
		if (scan.Units.Count > 1 && scan.Units.Any((ReplaceUnit u) => scan.Units.Any((ReplaceUnit o) => o != u && o.Keys.Intersect(u.Keys).Any())))
		{
			stackPanel.Children.Add(Text("Some parts are versions of the same costume: pick one of each.", 13.0, AccentHotBrush));
		}
		stackPanel.Children.Add(new ScrollViewer
		{
			Content = stackPanel2,
			MaxHeight = 300.0
		});
		stackPanel.Children.Add(clashNote);
		stackPanel.Children.Add(turnOff);
		if (scan.Skipped.Count > 0)
		{
			stackPanel.Children.Add(new TextBlock
			{
				Text = "Left out:\n" + string.Join("\n", scan.Skipped.Take(6)) + ((scan.Skipped.Count > 6) ? $"\n… and {scan.Skipped.Count - 6} more" : ""),
				FontSize = 12.0,
				Opacity = 0.6,
				TextWrapping = TextWrapping.Wrap
			});
		}
		Update();
		if (!(await ShowDialog((!source.HasValue) ? "Install Replacement Mod" : ("Install " + source.GetValueOrDefault().Mod.Name), stackPanel, confirm)))
		{
			return 0;
		}
		List<ReplaceUnit> units = (from b in boxes
			where b.Box.IsChecked == true
			select b.Unit).ToList();
		HashSet<string> keysChosen = units.SelectMany((ReplaceUnit u) => u.Keys).ToHashSet();
		List<ReplaceMod> off = ((turnOff.IsChecked == true) ? installed.Where((ReplaceMod m) => m.Keys.Any(keysChosen.Contains) && !units.Any((ReplaceUnit u) => u.Name.Equals(m.Name, StringComparison.OrdinalIgnoreCase))).ToList() : new List<ReplaceMod>());
		GameInstall game0 = game;
		if (await RunBusy("Installing…", () =>
		{
			if (game0.GameRunning())
			{
				throw new InvalidOperationException("Close the game first: it is using the mods.");
			}
			foreach (ReplaceMod item2 in off)
			{
				ReplaceMods.SetEnabled(game0, item2, enabled: false);
			}
			List<string> result = units.Select((ReplaceUnit u) => ReplaceMods.Install(game0, u)).ToList();
			foreach (string old in replacing ?? Array.Empty<string>())
			{
				if (!units.Any((ReplaceUnit u) => u.Name.Equals(old, StringComparison.OrdinalIgnoreCase)))
				{
					ReplaceMod replaceMod = ReplaceMods.Installed(game0).FirstOrDefault((ReplaceMod m) => m.Name.Equals(old, StringComparison.OrdinalIgnoreCase));
					if ((object)replaceMod != null)
					{
						ReplaceMods.Remove(game0, replaceMod);
					}
				}
			}
			return result;
		}) == null)
		{
			return 0;
		}
		if (source.HasValue)
		{
			(GbMod Mod, GbFile File) from = source.GetValueOrDefault();
			byte[] picture = null;
			GbImage gbImage = from.Mod.Images.FirstOrDefault();
			if ((object)gbImage != null)
			{
				try
				{
					picture = await banana.Image(gbImage.Medium);
				}
				catch (Exception)
				{
				}
			}
			foreach (ReplaceUnit item3 in units)
			{
				try
				{
					ModDownloads.Record(game, item3.Name, item3.Name, from.Mod, from.File, "replace");
					if (picture != null)
					{
						ReplaceMods.SavePreview(game, item3.Name, picture);
					}
				}
				catch (IOException)
				{
				}
			}
		}
		Refresh();
		selected = library?.Mods.FirstOrDefault((InstalledMod m) => m.Source == ModSource.Replace && m.Name.Equals(units[0].Name, StringComparison.OrdinalIgnoreCase)) ?? selected;
		RebuildInstalled();
		SetStatus("Installed " + string.Join(", ", units.Select((ReplaceUnit u) => u.Name)) + " in Modloader\\Characters." + ((off.Count > 0) ? (" Turned off: " + string.Join(", ", off.Select((ReplaceMod o) => o.Name)) + ".") : ""), SuccessBrush);
		return units.Count;
		void Update()
		{
			List<ReplaceUnit> chosen = (from b in boxes
				where b.Box.IsChecked == true
				select b.Unit).ToList();
			HashSet<string> keys = chosen.SelectMany((ReplaceUnit u) => u.Keys).ToHashSet();
			List<ReplaceMod> list = installed.Where((ReplaceMod m) => m.Keys.Any(keys.Contains) && !chosen.Any((ReplaceUnit u) => u.Name.Equals(m.Name, StringComparison.OrdinalIgnoreCase))).ToList();
			TextBlock textBlock = clashNote;
			bool isVisible = (turnOff.IsVisible = list.Count > 0);
			textBlock.IsVisible = isVisible;
			clashNote.Text = "Same files as " + string.Join(", ", list.Select((ReplaceMod c) => c.Name)) + ": the game loads neither copy of a file two mods share.";
			confirm.IsEnabled = chosen.Count > 0;
		}
	}

	private async Task<int> InstallReplaceFromBanana(GbMod mod, GbFile file, IReadOnlyCollection<string>? replacing = null)
	{
		string download = await DownloadWithProgress(file);
		if (download == null)
		{
			return 0;
		}
		try
		{
			return await InstallArchive(download, ReplaceMods.FolderName(mod.Name), (mod, file), replacing);
		}
		finally
		{
			try
			{
				File.Delete(download);
			}
			catch (Exception ex) when ((ex is IOException || ex is UnauthorizedAccessException) ? true : false)
			{
			}
		}
	}

	private Control ReplaceDetail(InstalledMod mod)
	{
		StackPanel stackPanel = new StackPanel
		{
			Spacing = 5.0
		};
		stackPanel.Children.Add(new TextBlock
		{
			Text = "Replaces",
			FontSize = 15.0,
			FontWeight = FontWeight.DemiBold
		});
		List<string> list = mod.Replacement?.Keys ?? new List<string>();
		stackPanel.Children.Add(new TextBlock
		{
			Text = ((list.Count == 0) ? "No model file the game can load." : ReplaceMods.Describe(list)),
			FontSize = 12.5,
			Opacity = 0.8,
			TextWrapping = TextWrapping.Wrap
		});
		stackPanel.Children.Add(Text($"{list.Count} game file{((list.Count == 1) ? "" : "s")}  ·  Modloader\\{(mod.Enabled ? "Characters" : "ModManager\\Disabled\\Characters")}\\{mod.Name}", 11.5, MutedBrush));
		foreach (var (replaceMod, keys) in ClashesOf(mod))
		{
			stackPanel.Children.Add(IssueLine(new IdIssue(IssueLevel.Error, $"Same files as {replaceMod.Name} ({ReplaceMods.Describe(keys)}): the game loads neither. Turn one of them off.")));
		}
		return new Border
		{
			Child = stackPanel,
			Padding = new Thickness(12.0, 10.0),
			CornerRadius = new CornerRadius(10.0),
			Background = new SolidColorBrush(Color.FromArgb(120, 0, 0, 0))
		};
	}

	private Button BuildUpdatesButton()
	{
		updatesButton = SmallButton("Check for Updates", Icons.Sync, (object? _, RoutedEventArgs _) =>
		{
			UpdatesClicked();
		});
		updatesButton.Height = 36.0;
		updatesButton.Margin = new Thickness(10.0, 0.0, 0.0, 0.0);
		ToolTip.SetTip(updatesButton, "Looks on GameBanana for newer files of the mods installed from there");
		return updatesButton;
	}

	private void ShowUpdatesButton()
	{
		Button button = updatesButton;
		Geometry icon = ((PendingUpdates > 0) ? Icons.Download : Icons.Sync);
		string text;
		if (checkingUpdates)
		{
			text = "Checking…";
		}
		else
		{
			text = ((PendingUpdates > 0) ? $"Update All ({PendingUpdates})" : "Check for Updates");
		}
		button.Content = ButtonContent(icon, text, 13.0);
		updatesButton.IsEnabled = !checkingUpdates && game != null && (PendingUpdates <= 0 || !gameRunning);
		if (PendingUpdates > 0)
		{
			updatesButton.Background = new SolidColorBrush(App.Accent);
			updatesButton.BorderThickness = new Thickness(0.0);
		}
		else
		{
			updatesButton.Background = new SolidColorBrush(Color.FromArgb(200, 44, 22, 27));
			updatesButton.BorderThickness = new Thickness(0.65);
		}
	}

	private Task UpdatesClicked()
	{
		if (PendingUpdates <= 0)
		{
			return CheckUpdates(manual: true);
		}
		return UpdateAll();
	}

	private async Task CheckUpdates(bool manual)
	{
		if (game == null || checkingUpdates)
		{
			return;
		}
		checkingUpdates = true;
		ShowUpdatesButton();
		try
		{
			HashSet<string> installed = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
			string[] array = new string[3] { game.Modloader, game.Mods, game.Disabled };
			foreach (string path in array)
			{
				if (!Directory.Exists(path))
				{
					continue;
				}
				foreach (string item in Directory.EnumerateFiles(path, "*.rb2mod"))
				{
					installed.Add(System.IO.Path.GetFileName(item));
				}
			}
			GameInstall game0 = game;
			updates = await ModUpdates.Check(banana, game0, (GbInstall r) => (!(r.Kind == "rb2mod")) ? ReplaceMods.Exists(game0, r.File) : installed.Contains(r.File), async (GbInstall r, GbFile f, CancellationToken cancel) => (!(r.Kind == "rb2mod")) ? (await ReplaceInstallable(f)) : ((await banana.Rb2ModsIn(f, cancel)).Count > 0));
			if (manual)
			{
				SetStatus((PendingUpdates == 0) ? "Every mod installed from GameBanana is up to date." : $"{PendingUpdates} update{((PendingUpdates == 1) ? "" : "s")} on GameBanana.", (PendingUpdates == 0) ? SuccessBrush : AccentHotBrush);
			}
		}
		catch (Exception ex) when ((ex is HttpRequestException || ex is TaskCanceledException || ex is InvalidDataException || ex is JsonException) ? true : false)
		{
			if (manual)
			{
				SetStatus("Couldn't check GameBanana: " + ((ex is TaskCanceledException) ? "it took too long to answer." : ex.Message), WarningBrush);
			}
		}
		finally
		{
			checkingUpdates = false;
			ShowUpdatesButton();
			RebuildInstalled();
		}
	}

	private ModUpdate? UpdateFor(InstalledMod mod)
	{
		return mod.Source switch
		{
			ModSource.Package => updates.FirstOrDefault((ModUpdate u) => u.Installed.Kind == "rb2mod" && string.Equals(u.Installed.File, System.IO.Path.GetFileName(mod.Path), StringComparison.OrdinalIgnoreCase)), 
			ModSource.Replace => updates.FirstOrDefault((ModUpdate u) => u.Installed.Kind == "replace" && string.Equals(u.Installed.File, System.IO.Path.GetFileName(mod.Path), StringComparison.OrdinalIgnoreCase)), 
			_ => null, 
		};
	}

	private Control UpdateBanner(ModUpdate update)
	{
		Grid grid = new Grid();
		grid.ColumnDefinitions.Add(new ColumnDefinition(GridLength.Star));
		grid.ColumnDefinitions.Add(new ColumnDefinition(GridLength.Auto));
		StackPanel stackPanel = new StackPanel
		{
			Spacing = 1.0,
			VerticalAlignment = VerticalAlignment.Center
		};
		stackPanel.Children.Add(Text("Update on GameBanana", 13.0, AccentHotBrush, bold: true));
		stackPanel.Children.Add(Text($"{update.File.Name}  ·  {update.File.Added.LocalDateTime:yyyy-MM-dd}  ·  {Size(update.File.Size)}", 11.5, MutedBrush));
		grid.Children.Add(stackPanel);
		Button button = DialogButton("Update", Icons.Download, primary: true);
		button.MinWidth = 96.0;
		button.Height = 32.0;
		button.IsEnabled = !gameRunning;
		button.Click += (object? _, RoutedEventArgs _) =>
		{
			UpdateOne(update);
		};
		Grid.SetColumn(button, 1);
		grid.Children.Add(button);
		return new Border
		{
			Child = grid,
			Padding = new Thickness(12.0, 8.0),
			CornerRadius = new CornerRadius(8.0),
			Background = new SolidColorBrush(Color.FromArgb(90, 241, 84, 50))
		};
	}

	private async Task<bool> UpdateOne(ModUpdate update)
	{
		if (game == null || library == null)
		{
			return false;
		}
		GbProfile profile;
		try
		{
			profile = await banana.Profile(update.Installed.ModId);
		}
		catch (Exception ex) when ((ex is HttpRequestException || ex is TaskCanceledException || ex is InvalidDataException || ex is JsonException) ? true : false)
		{
			await ShowMessage("Not updated", "Couldn't read the mod on GameBanana: " + ex.Message);
			return false;
		}
		List<ModUpdate> same = updates.Where((ModUpdate u) => u.Installed.ModId == update.Installed.ModId && u.File.Id == update.File.Id).ToList();
		int num;
		if (update.Installed.Kind == "replace")
		{
			num = await InstallReplaceFromBanana(profile.Mod, update.File, same.Select((ModUpdate u) => u.Installed.File).ToList());
		}
		else
		{
			List<InstalledMod> replacing = library.Mods.Where((InstalledMod m) => m.Source == ModSource.Package && same.Any((ModUpdate u) => string.Equals(u.Installed.File, System.IO.Path.GetFileName(m.Path), StringComparison.OrdinalIgnoreCase))).ToList();
			num = await InstallFromBanana(profile.Mod, update.File, replacing, ask: false);
		}
		if (num == 0)
		{
			return false;
		}
		updates.RemoveAll((ModUpdate u) => same.Contains(u));
		Refresh();
		ShowUpdatesButton();
		SetStatus(profile.Mod.Name + " updated.", SuccessBrush);
		return true;
	}

	private async Task UpdateAll()
	{
		int done = 0;
		foreach (ModUpdate item in (from u in updates
			group u by (ModId: u.Installed.ModId, Id: u.File.Id) into g
			select g.First()).ToList())
		{
			if (await UpdateOne(item))
			{
				done++;
			}
		}
		SetStatus((done == 0) ? "Nothing was updated." : $"{done} mod{((done == 1) ? "" : "s")} updated.", (done == 0) ? WarningBrush : SuccessBrush);
	}
}
