using System.Diagnostics;
using System.IO;
using System.Runtime.InteropServices;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Input;
using System.Windows.Interop;
using System.Windows.Media;
using Microsoft.Win32;
using xMenuForge.Settings.Controls;
using xMenuForge.Settings.Models;
using xMenuForge.Settings.Services;

namespace xMenuForge.Settings;

public partial class MainWindow : Window
{
    private AppConfig _config = new();
    private MenuItemConfig? _selectedBuiltIn;
    private MenuItemConfig? _selectedCustom;
    private MenuItemConfig? _selectedRuleCmd;
    private Point _dragStartPoint;

    [DllImport("dwmapi.dll")]
    private static extern int DwmSetWindowAttribute(IntPtr hwnd, int attr, ref int attrValue, int attrSize);

    [DllImport("user32.dll", CharSet = CharSet.Unicode)]
    private static extern IntPtr LoadImageW(IntPtr hInst, string name, uint type, int cx, int cy, uint fuLoad);

    [DllImport("user32.dll")]
    private static extern IntPtr SendMessage(IntPtr hWnd, uint msg, IntPtr wParam, IntPtr lParam);

    [DllImport("user32.dll")]
    private static extern int GetSystemMetrics(int nIndex);

    private const uint WM_SETICON = 0x0080;
    private const uint IMAGE_ICON = 1;
    private const uint LR_LOADFROMFILE = 0x0010;
    private const int SM_CXICON = 11;
    private const int SM_CYICON = 12;
    private const int SM_CXSMICON = 49;
    private const int SM_CYSMICON = 50;

    public MainWindow()
    {
        InitializeComponent();
        SourceInitialized += (_, _) => ApplyDwmDarkFrame();
        Loaded += async (_, _) =>
        {
            _config = ConfigService.Load();
            FitToWorkArea();
            if (_config.Appearance.WindowMaximized)
            {
                WindowState = WindowState.Maximized;
            }
            BuildCategoryRuleCheckboxes();
            RefreshAllViews();
            await RefreshHealthAsync();
        };
    }

    private void FitToWorkArea()
    {
        var wa = SystemParameters.WorkArea;
        MaxHeight = wa.Height + 14;
        MaxWidth = wa.Width + 14;
        double targetW = Math.Min(Width, wa.Width - 36);
        double targetH = Math.Min(Height, wa.Height - 36);
        if (targetW >= MinWidth) Width = targetW;
        if (targetH >= MinHeight) Height = targetH;
        Left = wa.Left + Math.Max(0, (wa.Width - Width) / 2);
        Top = wa.Top + Math.Max(0, (wa.Height - Height) / 2);
    }

    private void ApplyDwmDarkFrame()
    {
        var hwnd = new WindowInteropHelper(this).Handle;
        if (hwnd == IntPtr.Zero) return;
        int useDark = 1;
        DwmSetWindowAttribute(hwnd, 20, ref useDark, sizeof(int)); // DWMWA_USE_IMMERSIVE_DARK_MODE
        int cornerPref = 2; // DWMWCP_ROUND
        DwmSetWindowAttribute(hwnd, 33, ref cornerPref, sizeof(int));

        var icoPath = Path.Combine(AppContext.BaseDirectory, "xMenuForge.ico");
        if (File.Exists(icoPath))
        {
            var hBig = LoadImageW(IntPtr.Zero, icoPath, IMAGE_ICON, GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON), LR_LOADFROMFILE);
            var hSmall = LoadImageW(IntPtr.Zero, icoPath, IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_LOADFROMFILE);
            if (hBig != IntPtr.Zero) SendMessage(hwnd, WM_SETICON, (IntPtr)1, hBig);
            if (hSmall != IntPtr.Zero) SendMessage(hwnd, WM_SETICON, IntPtr.Zero, hSmall);
        }
    }

    private void SaveConfigWithFeedback(string status = "All changes saved")
    {
        NormalizeOrder();
        ConfigService.Save(_config);
        SaveStatusText.Text = $"{status} ({DateTime.Now:HH:mm:ss})";
        RefreshOverviewCounts();
        RefreshLivePreview();
    }

    private void NormalizeOrder()
    {
        int i = 0;
        foreach (var item in _config.Items)
        {
            item.Order = i++;
        }
    }

    private void RefreshAllViews()
    {
        RefreshOverviewCounts();
        RefreshLogs();
        RefreshDesignerList();
        RefreshBuiltInCommands();
        RefreshCustomCommandsList();
        RefreshRulesCommandList();
        LoadExecutionFields();
        LoadAppearanceFields();
        LoadIntegrationsFields();
        RefreshLivePreview();
    }

    // =========================================================================
    // Window Chrome & Navigation
    // =========================================================================

    private void Minimize_Click(object sender, RoutedEventArgs e) => WindowState = WindowState.Minimized;

    private void Maximize_Click(object sender, RoutedEventArgs e)
    {
        WindowState = WindowState == WindowState.Maximized ? WindowState.Normal : WindowState.Maximized;
    }

    private void Window_StateChanged(object sender, EventArgs e)
    {
        bool isMax = WindowState == WindowState.Maximized;
        if (RootFrameBorder != null)
        {
            RootFrameBorder.Padding = isMax ? new Thickness(7) : new Thickness(0);
        }
        if (MaxGlyph != null)
        {
            MaxGlyph.Data = Geometry.Parse(isMax
                ? "M1,3 L7,3 L7,9 L1,9 Z M3,1 L9,1 L9,7"
                : "M1,1 L9,1 L9,9 L1,9 Z");
        }
        if (_config.Items.Count > 0 && _config.Appearance.WindowMaximized != isMax)
        {
            _config.Appearance.WindowMaximized = isMax;
            ConfigService.Save(_config);
        }
    }

    private void Window_Closing(object sender, System.ComponentModel.CancelEventArgs e)
    {
        if (_config.Items.Count > 0)
        {
            _config.Appearance.WindowMaximized = WindowState == WindowState.Maximized;
            ConfigService.Save(_config);
        }
    }

    private void Close_Click(object sender, RoutedEventArgs e) => Close();

    private void Nav_Checked(object sender, RoutedEventArgs e)
    {
        if (PageOverview == null || sender is not RadioButton rb || rb.Tag is not string tag) return;

        PageOverview.Visibility = tag == "Overview" ? Visibility.Visible : Visibility.Collapsed;
        PageMenuDesigner.Visibility = tag == "MenuDesigner" ? Visibility.Visible : Visibility.Collapsed;
        PageCommands.Visibility = tag == "Commands" ? Visibility.Visible : Visibility.Collapsed;
        PageCustomCommands.Visibility = tag == "CustomCommands" ? Visibility.Visible : Visibility.Collapsed;
        PageExecution.Visibility = tag == "Execution" ? Visibility.Visible : Visibility.Collapsed;
        PageAppearance.Visibility = tag == "Appearance" ? Visibility.Visible : Visibility.Collapsed;
        PageContextRules.Visibility = tag == "ContextRules" ? Visibility.Visible : Visibility.Collapsed;
        PageIntegrations.Visibility = tag == "Integrations" ? Visibility.Visible : Visibility.Collapsed;
        PageDiagnostics.Visibility = tag == "Diagnostics" ? Visibility.Visible : Visibility.Collapsed;

        if (tag == "MenuDesigner")
        {
            RefreshDesignerList();
            RefreshLivePreview();
        }
        else if (tag == "Diagnostics" || tag == "Overview")
        {
            RefreshLogs();
        }
    }

    private void QuickNewCustom_Click(object sender, RoutedEventArgs e)
    {
        NavCustom.IsChecked = true;
        AddCustomCommand_Click(sender, e);
    }

    private void QuickOpenDesigner_Click(object sender, RoutedEventArgs e) => NavDesigner.IsChecked = true;

    // =========================================================================
    // 1. Overview & Logs
    // =========================================================================

    private void RefreshOverviewCounts()
    {
        int totalCmds = _config.Items.Count(i => i.Kind == "command" && i.Enabled);
        int customCmds = _config.Items.Count(i => i.Kind == "command" && !i.BuiltIn);
        OverviewCmdCount.Text = $"{totalCmds} enabled";
        OverviewCustomCount.Text = $"{customCmds} custom command(s) configured";
        OverviewSubmenuMode.Text = _config.Appearance.ModernSubmenuMode is "single" or "flatten"
            ? "Single Root (Flat)"
            : "Direct Root (Native)";
    }

    private void RefreshLogs()
    {
        var logs = ConfigService.LoadExecutionLogs(80);
        OverviewActivityList.Items.Clear();
        DiagnosticsLogList.Items.Clear();

        if (logs.Count == 0)
        {
            var empty = new TextBlock { Text = "No command executions recorded yet.", Foreground = (Brush)FindResource("TextMutedBrush"), Margin = new Thickness(6) };
            OverviewActivityList.Items.Add(empty);
            DiagnosticsLogList.Items.Add(new TextBlock { Text = "No execution logs yet. Run a command from Explorer or Test Run a custom command.", Foreground = (Brush)FindResource("TextMutedBrush"), Margin = new Thickness(6) });
            return;
        }

        foreach (var log in logs.Take(12))
        {
            OverviewActivityList.Items.Add(BuildLogRow(log, compact: true));
        }
        foreach (var log in logs)
        {
            DiagnosticsLogList.Items.Add(BuildLogRow(log, compact: false));
        }
    }

    private UIElement BuildLogRow(ExecutionLogEntry log, bool compact)
    {
        var panel = new StackPanel { Margin = new Thickness(2, 2, 2, 4) };
        var top = new DockPanel();
        var badge = new Border
        {
            CornerRadius = new CornerRadius(4),
            Padding = new Thickness(6, 1, 6, 1),
            Margin = new Thickness(0, 0, 8, 0),
            Background = log.Success ? new SolidColorBrush(Color.FromRgb(22, 56, 36)) : new SolidColorBrush(Color.FromRgb(74, 24, 29))
        };
        badge.Child = new TextBlock
        {
            Text = log.Success ? $"OK ({log.ExitCode})" : $"ERR ({log.ExitCode})",
            FontSize = 11,
            FontWeight = FontWeights.SemiBold,
            Foreground = log.Success ? (Brush)FindResource("SuccessBrush") : (Brush)FindResource("DangerBrush")
        };
        DockPanel.SetDock(badge, Dock.Left);
        top.Children.Add(badge);

        var title = new TextBlock { Text = log.Title, FontWeight = FontWeights.SemiBold, VerticalAlignment = VerticalAlignment.Center };
        top.Children.Add(title);

        var meta = new TextBlock
        {
            Text = $"{log.DurationMs}ms  •  {log.ConsoleVisibility}  •  {log.TimestampUtc}",
            FontSize = 11,
            Foreground = (Brush)FindResource("TextMutedBrush"),
            HorizontalAlignment = HorizontalAlignment.Right,
            VerticalAlignment = VerticalAlignment.Center
        };
        top.Children.Add(meta);
        panel.Children.Add(top);

        if (!compact)
        {
            if (!string.IsNullOrWhiteSpace(log.Executable))
            {
                panel.Children.Add(new TextBlock
                {
                    Text = $"{log.Executable} {log.Arguments}".Trim(),
                    FontSize = 11,
                    FontFamily = new FontFamily("Cascadia Code, Consolas"),
                    Foreground = (Brush)FindResource("TextSecondaryBrush"),
                    TextTrimming = TextTrimming.CharacterEllipsis,
                    Margin = new Thickness(0, 3, 0, 0)
                });
            }
            if (!string.IsNullOrWhiteSpace(log.ErrorMessage))
            {
                panel.Children.Add(new TextBlock
                {
                    Text = log.ErrorMessage,
                    FontSize = 11,
                    Foreground = (Brush)FindResource("DangerBrush"),
                    TextWrapping = TextWrapping.Wrap,
                    Margin = new Thickness(0, 2, 0, 0)
                });
            }
            if (!string.IsNullOrWhiteSpace(log.OutputSnippet))
            {
                panel.Children.Add(new TextBlock
                {
                    Text = log.OutputSnippet.Trim(),
                    FontSize = 11,
                    FontFamily = new FontFamily("Cascadia Code, Consolas"),
                    Foreground = (Brush)FindResource("TextMutedBrush"),
                    TextWrapping = TextWrapping.Wrap,
                    MaxHeight = 64,
                    Margin = new Thickness(0, 2, 0, 0)
                });
            }
        }
        return panel;
    }

    private void RefreshLogs_Click(object sender, RoutedEventArgs e) => RefreshLogs();

    // =========================================================================
    // 2. Menu Designer (Drag & Drop + Categories + Live Preview)
    // =========================================================================

    private sealed class DesignerRow
    {
        public MenuItemConfig Item { get; init; } = new();
        public int Depth { get; init; }
    }

    private List<DesignerRow> BuildOrderedHierarchy()
    {
        var result = new List<DesignerRow>();
        var visited = new HashSet<string>();

        void Walk(string parentId, int depth)
        {
            var kids = _config.Items.Where(i => i.ParentId == parentId).OrderBy(i => i.Order).ToList();
            foreach (var k in kids)
            {
                if (!visited.Add(k.Id)) continue;
                result.Add(new DesignerRow { Item = k, Depth = depth });
                if (k.Kind is "category" or "command")
                {
                    Walk(k.Id, depth + 1);
                }
            }
        }

        Walk("", 0);
        foreach (var orphan in _config.Items.Where(i => !visited.Contains(i.Id)))
        {
            result.Add(new DesignerRow { Item = orphan, Depth = 0 });
        }
        return result;
    }

    private void RefreshDesignerList()
    {
        var prevIds = DesignerList.SelectedItems.OfType<ListBoxItem>().Select(x => x.Tag as string).Where(x => x != null).ToHashSet();
        DesignerList.Items.Clear();

        foreach (var row in BuildOrderedHierarchy())
        {
            var item = row.Item;
            var lbi = new ListBoxItem { Tag = item.Id };
            var grid = new Grid { Margin = new Thickness(row.Depth * 22, 0, 0, 0) };
            grid.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto });
            grid.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(1, GridUnitType.Star) });
            grid.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto });

            var iconImg = item.Kind != "separator" ? IconPickerService.LoadIconPreview(item.Icon, _config.Appearance.IconTheme) : null;
            if (iconImg != null)
            {
                var img = new Image
                {
                    Source = iconImg,
                    Width = 16,
                    Height = 16,
                    Margin = new Thickness(0, 0, 10, 0),
                    VerticalAlignment = VerticalAlignment.Center
                };
                RenderOptions.SetBitmapScalingMode(img, BitmapScalingMode.HighQuality);
                Grid.SetColumn(img, 0);
                grid.Children.Add(img);
            }
            else
            {
                string glyph = item.Kind switch
                {
                    "category" => "\uE8B7",
                    "separator" => "\uE949",
                    _ => item.BuiltIn ? "\uE756" : "\uE943"
                };
                var iconTb = new TextBlock
                {
                    Text = glyph,
                    FontFamily = new FontFamily("Segoe Fluent Icons, Segoe MDL2 Assets"),
                    FontSize = 13,
                    Foreground = item.Kind == "category" ? (Brush)FindResource("AccentBrush") : (Brush)FindResource("TextSecondaryBrush"),
                    Margin = new Thickness(0, 0, 10, 0),
                    VerticalAlignment = VerticalAlignment.Center
                };
                Grid.SetColumn(iconTb, 0);
                grid.Children.Add(iconTb);
            }

            var titleTb = new TextBlock
            {
                Text = item.Kind == "separator" ? "────────── Separator ──────────" : item.Title,
                FontWeight = item.Kind == "category" ? FontWeights.SemiBold : FontWeights.Normal,
                Foreground = item.Enabled ? (Brush)FindResource("TextPrimaryBrush") : (Brush)FindResource("TextMutedBrush"),
                VerticalAlignment = VerticalAlignment.Center
            };
            Grid.SetColumn(titleTb, 1);
            grid.Children.Add(titleTb);

            string modTag = item.Rules.ModifierKey switch
            {
                "ctrl" => " [Ctrl]",
                "alt" => " [Alt]",
                "ctrl_alt" => " [Ctrl+Alt]",
                _ => ""
            };
            var statusTb = new TextBlock
            {
                Text = (!item.Enabled ? "Disabled" : (item.Kind == "category" ? "Category" : (item.BuiltIn ? "Built-in" : "Custom"))) + modTag,
                FontSize = 11,
                Foreground = string.IsNullOrEmpty(modTag) ? (Brush)FindResource("TextMutedBrush") : (Brush)FindResource("AccentBrush"),
                VerticalAlignment = VerticalAlignment.Center
            };
            Grid.SetColumn(statusTb, 2);
            grid.Children.Add(statusTb);

            lbi.Content = grid;
            DesignerList.Items.Add(lbi);
            if (prevIds.Contains(item.Id)) lbi.IsSelected = true;
        }
    }

    private List<MenuItemConfig> GetSelectedDesignerItems()
    {
        var ids = DesignerList.SelectedItems.OfType<ListBoxItem>().Select(x => x.Tag as string).Where(x => !string.IsNullOrEmpty(x)).ToHashSet();
        return _config.Items.Where(i => ids.Contains(i.Id)).ToList();
    }

    private MenuItemConfig? GetSelectedDesignerItem() => GetSelectedDesignerItems().FirstOrDefault();

    private void DesignerList_PreviewMouseLeftButtonDown(object sender, MouseButtonEventArgs e)
    {
        _dragStartPoint = e.GetPosition(null);
    }

    private void DesignerList_PreviewMouseMove(object sender, MouseEventArgs e)
    {
        if (e.LeftButton != MouseButtonState.Pressed) return;
        if ((Keyboard.Modifiers & (ModifierKeys.Shift | ModifierKeys.Control)) != 0) return;
        Point pos = e.GetPosition(null);
        if (Math.Abs(pos.X - _dragStartPoint.X) < SystemParameters.MinimumHorizontalDragDistance &&
            Math.Abs(pos.Y - _dragStartPoint.Y) < SystemParameters.MinimumVerticalDragDistance)
            return;

        var selected = GetSelectedDesignerItems();
        if (selected.Count > 0)
        {
            string payload = string.Join("\n", selected.Select(s => s.Id));
            DragDrop.DoDragDrop(DesignerList, payload, DragDropEffects.Move);
        }
    }

    private void DesignerList_Drop(object sender, DragEventArgs e)
    {
        if (!e.Data.GetDataPresent(DataFormats.StringFormat)) return;
        var draggedIds = ((string)e.Data.GetData(DataFormats.StringFormat))
            .Split('\n', StringSplitOptions.RemoveEmptyEntries);
        var draggedItems = _config.Items.Where(i => draggedIds.Contains(i.Id)).ToList();
        if (draggedItems.Count == 0) return;

        var targetElem = e.OriginalSource as DependencyObject;
        while (targetElem != null && targetElem is not ListBoxItem)
            targetElem = VisualTreeHelper.GetParent(targetElem);

        if (targetElem is ListBoxItem targetLbi && targetLbi.Tag is string targetId && !draggedIds.Contains(targetId))
        {
            var target = _config.Items.FirstOrDefault(i => i.Id == targetId);
            if (target == null) return;

            string newParent = target.Kind == "category" ? target.Id : target.ParentId;
            foreach (var d in draggedItems) _config.Items.Remove(d);
            int targetIdx = _config.Items.IndexOf(target);
            if (target.Kind == "category") targetIdx++;
            foreach (var d in draggedItems)
            {
                if (d.Id != newParent) d.ParentId = newParent;
                _config.Items.Insert(targetIdx++, d);
            }
            SaveConfigWithFeedback($"Moved {draggedItems.Count} item(s)");
            RefreshDesignerList();
        }
    }

    private static readonly string[] ColorfulRandomIcons =
    [
        @"C:\Windows\System32\imageres.dll,3",
        @"C:\Windows\System32\imageres.dll,15",
        @"C:\Windows\System32\imageres.dll,16",
        @"C:\Windows\System32\imageres.dll,20",
        @"C:\Windows\System32\imageres.dll,45",
        @"C:\Windows\System32\imageres.dll,54",
        @"C:\Windows\System32\imageres.dll,56",
        @"C:\Windows\System32\imageres.dll,64",
        @"C:\Windows\System32\imageres.dll,67",
        @"C:\Windows\System32\imageres.dll,77",
        @"C:\Windows\System32\imageres.dll,89",
        @"C:\Windows\System32\imageres.dll,90",
        @"C:\Windows\System32\imageres.dll,102",
        @"C:\Windows\System32\imageres.dll,108",
        @"C:\Windows\System32\imageres.dll,114",
        @"C:\Windows\System32\imageres.dll,139",
        @"C:\Windows\System32\imageres.dll,165",
        @"C:\Windows\System32\imageres.dll,166",
        @"C:\Windows\System32\imageres.dll,168",
        @"C:\Windows\System32\imageres.dll,174",
        @"C:\Windows\System32\imageres.dll,183",
        @"C:\Windows\System32\imageres.dll,262",
        @"C:\Windows\System32\imageres.dll,268",
        @"C:\Windows\System32\imageres.dll,272",
        @"C:\Windows\System32\imageres.dll,297",
        @"C:\Windows\System32\shell32.dll,13",
        @"C:\Windows\System32\shell32.dll,21",
        @"C:\Windows\System32\shell32.dll,43",
        @"C:\Windows\System32\shell32.dll,71",
        @"C:\Windows\System32\shell32.dll,137",
        @"C:\Windows\System32\shell32.dll,167"
    ];

    private static string PickRandomColorfulIcon(string? exclude = null)
    {
        var pool = string.IsNullOrWhiteSpace(exclude)
            ? ColorfulRandomIcons
            : ColorfulRandomIcons.Where(i => !string.Equals(i, exclude, StringComparison.OrdinalIgnoreCase)).ToArray();
        if (pool.Length == 0) pool = ColorfulRandomIcons;
        return pool[Random.Shared.Next(pool.Length)];
    }

    private void DesignerAddCategory_Click(object sender, RoutedEventArgs e)
    {
        var name = DarkDialog.Prompt(this, "New Category", "Enter a name for the submenu category:", "Developer Tools");
        if (string.IsNullOrWhiteSpace(name)) return;
        var cat = new MenuItemConfig
        {
            Id = "cat." + Guid.NewGuid().ToString("N")[..8],
            Kind = "category",
            Title = name.Trim(),
            Icon = PickRandomColorfulIcon(),
            Order = _config.Items.Count
        };
        _config.Items.Add(cat);
        SaveConfigWithFeedback("Added category");
        RefreshDesignerList();
        RefreshCustomCommandsList();
    }

    private void DesignerAddSeparator_Click(object sender, RoutedEventArgs e)
    {
        var sel = GetSelectedDesignerItem();
        var sep = new MenuItemConfig
        {
            Id = "sep." + Guid.NewGuid().ToString("N")[..8],
            Kind = "separator",
            ParentId = sel?.ParentId ?? "",
            Title = "---",
            Order = _config.Items.Count
        };
        int idx = sel != null ? _config.Items.IndexOf(sel) + 1 : _config.Items.Count;
        _config.Items.Insert(idx, sep);
        SaveConfigWithFeedback("Added separator");
        RefreshDesignerList();
    }

    private void DesignerMoveUp_Click(object sender, RoutedEventArgs e)
    {
        var selected = GetSelectedDesignerItems();
        if (selected.Count == 0) return;
        bool moved = false;
        foreach (var sel in selected)
        {
            int idx = _config.Items.IndexOf(sel);
            if (idx > 0 && !selected.Contains(_config.Items[idx - 1]))
            {
                _config.Items.RemoveAt(idx);
                _config.Items.Insert(idx - 1, sel);
                moved = true;
            }
        }
        if (moved)
        {
            SaveConfigWithFeedback($"Moved {selected.Count} item(s) up");
            RefreshDesignerList();
        }
    }

    private void DesignerMoveDown_Click(object sender, RoutedEventArgs e)
    {
        var selected = GetSelectedDesignerItems();
        if (selected.Count == 0) return;
        bool moved = false;
        for (int i = selected.Count - 1; i >= 0; i--)
        {
            var sel = selected[i];
            int idx = _config.Items.IndexOf(sel);
            if (idx >= 0 && idx < _config.Items.Count - 1 && !selected.Contains(_config.Items[idx + 1]))
            {
                _config.Items.RemoveAt(idx);
                _config.Items.Insert(idx + 1, sel);
                moved = true;
            }
        }
        if (moved)
        {
            SaveConfigWithFeedback($"Moved {selected.Count} item(s) down");
            RefreshDesignerList();
        }
    }

    private void DesignerNest_Click(object sender, RoutedEventArgs e)
    {
        var selected = GetSelectedDesignerItems();
        if (selected.Count == 0) return;
        var parents = _config.Items.Where(i =>
            (i.Kind == "category" || (i.Kind == "command" && string.IsNullOrEmpty(i.ParentId))) &&
            !selected.Contains(i)).ToList();
        if (parents.Count == 0)
        {
            DarkDialog.ShowInfo(this, "No Parent Available", "Create a category or root command first.");
            return;
        }
        int firstIdx = _config.Items.IndexOf(selected[0]);
        var targetParent = _config.Items.Take(firstIdx).LastOrDefault(i =>
            (i.Kind == "category" || (i.Kind == "command" && string.IsNullOrEmpty(i.ParentId))) &&
            !selected.Contains(i)) ?? parents[0];
        foreach (var sel in selected)
        {
            if (sel.Id != targetParent.Id) sel.ParentId = targetParent.Id;
        }
        SaveConfigWithFeedback($"Nested {selected.Count} item(s) into '{targetParent.Title}'");
        RefreshDesignerList();
    }

    private void DesignerUnnest_Click(object sender, RoutedEventArgs e)
    {
        var selected = GetSelectedDesignerItems();
        if (selected.Count == 0) return;
        foreach (var sel in selected) sel.ParentId = "";
        SaveConfigWithFeedback($"Moved {selected.Count} item(s) to root");
        RefreshDesignerList();
    }

    private void DesignerRename_Click(object sender, RoutedEventArgs e)
    {
        var sel = GetSelectedDesignerItem();
        if (sel == null || sel.Kind == "separator") return;
        var newName = DarkDialog.Prompt(this, "Rename Item", $"Enter a new display name for '{sel.Title}':", sel.Title);
        if (string.IsNullOrWhiteSpace(newName) || newName.Trim() == sel.Title) return;
        sel.Title = newName.Trim();
        SaveConfigWithFeedback($"Renamed to '{sel.Title}'");
        RefreshDesignerList();
        RefreshBuiltInCommands();
        RefreshCustomCommandsList();
        RefreshRulesCommandList();
    }

    private void DesignerChangeIcon_Click(object sender, RoutedEventArgs e)
    {
        var selected = GetSelectedDesignerItems().Where(s => s.Kind != "separator").ToList();
        if (selected.Count == 0) return;
        var picked = IconPickerService.PickIcon(this, selected[0].Icon);
        if (picked == null) return;
        foreach (var item in selected) item.Icon = picked;
        SaveConfigWithFeedback($"Updated icon for {selected.Count} item(s)");
        RefreshDesignerList();
        RefreshBuiltInCommands();
        RefreshCustomCommandsList();
    }

    private void DesignerList_MouseDoubleClick(object sender, MouseButtonEventArgs e)
    {
        DesignerRename_Click(sender, e);
    }

    private void DesignerList_KeyDown(object sender, KeyEventArgs e)
    {
        if (e.Key == Key.F2)
        {
            DesignerRename_Click(sender, e);
            e.Handled = true;
        }
    }

    private void DesignerToggleEnabled_Click(object sender, RoutedEventArgs e)
    {
        var selected = GetSelectedDesignerItems();
        if (selected.Count == 0) return;
        bool targetState = !selected.All(s => s.Enabled);
        foreach (var sel in selected) sel.Enabled = targetState;
        SaveConfigWithFeedback($"{(targetState ? "Enabled" : "Disabled")} {selected.Count} item(s)");
        RefreshDesignerList();
        RefreshBuiltInCommands();
    }

    private bool _updatingDesignerModifier;

    private void DesignerList_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        var selected = GetSelectedDesignerItems().Where(s => s.Kind != "separator").ToList();
        if (DesignerModifierCombo == null) return;
        _updatingDesignerModifier = true;
        DesignerModifierCombo.IsEnabled = selected.Count > 0;
        SelectComboByTag(DesignerModifierCombo, selected.FirstOrDefault()?.Rules.ModifierKey ?? "none");
        _updatingDesignerModifier = false;
    }

    private void DesignerModifier_Changed(object sender, SelectionChangedEventArgs e)
    {
        if (_updatingDesignerModifier) return;
        var selected = GetSelectedDesignerItems().Where(s => s.Kind != "separator").ToList();
        if (selected.Count == 0) return;
        string mod = GetSelectedComboTag(DesignerModifierCombo, "none");
        bool changed = false;
        foreach (var sel in selected)
        {
            if (sel.Rules.ModifierKey != mod)
            {
                sel.Rules.ModifierKey = mod;
                changed = true;
            }
        }
        if (!changed) return;
        SaveConfigWithFeedback($"Updated modifier for {selected.Count} item(s)");
        RefreshDesignerList();
        RefreshBuiltInCommands();
    }

    private void DesignerDelete_Click(object sender, RoutedEventArgs e)
    {
        var selected = GetSelectedDesignerItems();
        if (selected.Count == 0) return;
        var deletable = selected.Where(s => !(s.BuiltIn && s.Kind == "command")).ToList();
        if (deletable.Count == 0)
        {
            DarkDialog.ShowInfo(this, "Built-in Command", "Built-in commands cannot be deleted; use 'Toggle Enabled' to hide them.");
            return;
        }
        string label = deletable.Count == 1 ? $"'{deletable[0].Title}'" : $"{deletable.Count} selected items";
        if (!DarkDialog.Confirm(this, "Delete Items", $"Delete {label}? Any nested items will be moved to root.")) return;
        foreach (var sel in deletable)
        {
            foreach (var child in _config.Items.Where(i => i.ParentId == sel.Id)) child.ParentId = "";
            _config.Items.Remove(sel);
        }
        SaveConfigWithFeedback($"Deleted {deletable.Count} item(s)");
        RefreshDesignerList();
        RefreshCustomCommandsList();
    }

    private void PreviewContext_Changed(object sender, SelectionChangedEventArgs e) => RefreshLivePreview();

    private void RefreshLivePreview()
    {
        if (LivePreviewPanel == null) return;
        LivePreviewPanel.Children.Clear();

        string ctxMode = ((PreviewContextCombo.SelectedItem as ComboBoxItem)?.Tag as string) ?? "file";
        string simMod = ((PreviewModifierCombo?.SelectedItem as ComboBoxItem)?.Tag as string) ?? "none";
        bool ctrlHeld = simMod is "ctrl" or "ctrl_alt";
        bool altHeld = simMod is "alt" or "ctrl_alt";

        bool MatchesMod(MenuItemConfig item)
        {
            return item.Rules.ModifierKey switch
            {
                "ctrl" => ctrlHeld,
                "alt" => altHeld,
                "ctrl_alt" => ctrlHeld && altHeld,
                _ => true
            };
        }

        bool Matches(MenuItemConfig item)
        {
            if (!item.Enabled) return false;
            if (item.Kind == "separator") return true;
            if (!MatchesMod(item)) return false;
            if (item.Kind != "command") return true;
            if (item.BuiltIn && item.BuiltInAction == "settings") return true;
            return ctxMode switch
            {
                "folder" => item.Rules.ShowOnFolders,
                "background" => item.Rules.ShowOnBackground,
                _ => item.Rules.ShowOnFiles
            };
        }

        bool isSingle = _config.Appearance.ModernSubmenuMode is "single" or "flatten";
        var header = new TextBlock
        {
            Text = isSingle ? $"{_config.Appearance.RootMenuTitle}  \u25B8" : "Windows 11 Root Context Menu",
            FontWeight = FontWeights.SemiBold,
            Foreground = (Brush)FindResource("AccentBrush"),
            Margin = new Thickness(6, 4, 6, 8)
        };
        LivePreviewPanel.Children.Add(header);

        bool flatten = isSingle;
        var topItems = _config.Items.Where(i => i.Enabled && string.IsNullOrEmpty(i.ParentId)).OrderBy(i => i.Order).ToList();

        void AddPreviewRow(string text, bool isCategory, int indent = 0)
        {
            var bd = new Border
            {
                CornerRadius = new CornerRadius(5),
                Padding = new Thickness(10 + indent * 14, 6, 10, 6),
                Margin = new Thickness(2, 1, 2, 1),
                Background = isCategory ? new SolidColorBrush(Color.FromRgb(26, 32, 46)) : Brushes.Transparent
            };
            bd.Child = new TextBlock
            {
                Text = isCategory ? $"{text}   \u25B8" : text,
                FontSize = 12.5,
                Foreground = (Brush)FindResource("TextPrimaryBrush")
            };
            LivePreviewPanel.Children.Add(bd);
        }

        void AddSepRow()
        {
            LivePreviewPanel.Children.Add(new Border { Height = 1, Background = (Brush)FindResource("BorderSubtleBrush"), Margin = new Thickness(8, 5, 8, 5) });
        }

        foreach (var item in topItems)
        {
            if (item.Kind == "separator")
            {
                AddSepRow();
            }
            else if (item.Kind == "category")
            {
                if (!MatchesMod(item)) continue;
                var kids = _config.Items.Where(k => k.ParentId == item.Id && k.Kind == "command" && Matches(k)).OrderBy(k => k.Order).ToList();
                if (kids.Count == 0) continue;
                if (flatten)
                {
                    AddSepRow();
                    foreach (var k in kids) AddPreviewRow(k.Title, false);
                    AddSepRow();
                }
                else
                {
                    AddPreviewRow(item.Title, true);
                    foreach (var k in kids) AddPreviewRow(k.Title, false, indent: 1);
                }
            }
            else if (Matches(item) || _config.Items.Any(k => k.ParentId == item.Id && k.Kind == "command" && Matches(k)))
            {
                var subKids = _config.Items.Where(k => k.ParentId == item.Id && k.Kind == "command" && Matches(k)).OrderBy(k => k.Order).ToList();
                if (subKids.Count > 0 && !flatten)
                {
                    AddPreviewRow(item.Title, true);
                    if (Matches(item)) AddPreviewRow(item.Title, false, indent: 1);
                    foreach (var k in subKids) AddPreviewRow(k.Title, false, indent: 1);
                }
                else if (Matches(item))
                {
                    AddPreviewRow(item.Title, false);
                }
            }
        }
    }

    // =========================================================================
    // 3. Built-in Commands (Full Master-Detail Editor + Native Icon Picker)
    // =========================================================================

    private void RefreshBuiltInCommands()
    {
        if (BuiltInList == null) return;
        string? prevId = _selectedBuiltIn?.Id;
        string filter = (BuiltInSearchBox?.Text ?? "").Trim();

        BuiltInList.Items.Clear();

        BuiltInCategoryCombo.Items.Clear();
        BuiltInCategoryCombo.Items.Add(new ComboBoxItem { Content = "(Root Level)", Tag = "" });
        foreach (var cat in _config.Items.Where(i => i.Kind == "category"))
        {
            BuiltInCategoryCombo.Items.Add(new ComboBoxItem { Content = cat.Title, Tag = cat.Id });
        }
        foreach (var cmd in _config.Items.Where(i => i.Kind == "command" && string.IsNullOrEmpty(i.ParentId) && i.Id != prevId))
        {
            BuiltInCategoryCombo.Items.Add(new ComboBoxItem { Content = $"{cmd.Title} (Command Submenu)", Tag = cmd.Id });
        }

        var items = _config.Items
            .Where(i => i.BuiltIn && i.Kind == "command")
            .OrderBy(i => i.Order)
            .ToList();

        if (!string.IsNullOrEmpty(filter))
        {
            items = items.Where(i =>
                i.Title.Contains(filter, StringComparison.OrdinalIgnoreCase) ||
                i.Description.Contains(filter, StringComparison.OrdinalIgnoreCase) ||
                i.BuiltInAction.Contains(filter, StringComparison.OrdinalIgnoreCase)).ToList();
        }

        ListBoxItem? toSelect = null;
        foreach (var item in items)
        {
            var row = new Grid();
            row.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto });
            row.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(1, GridUnitType.Star) });
            row.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto });

            var iconSrc = IconPickerService.LoadIconPreview(item.Icon, _config.Appearance.IconTheme);
            if (iconSrc != null)
            {
                var img = new Image { Source = iconSrc, Width = 16, Height = 16, Margin = new Thickness(0, 0, 8, 0), VerticalAlignment = VerticalAlignment.Center };
                RenderOptions.SetBitmapScalingMode(img, BitmapScalingMode.HighQuality);
                Grid.SetColumn(img, 0);
                row.Children.Add(img);
            }
            else
            {
                var glyph = new TextBlock
                {
                    Text = "\uE756",
                    FontFamily = new FontFamily("Segoe Fluent Icons, Segoe MDL2 Assets"),
                    FontSize = 13,
                    Foreground = (Brush)FindResource("TextSecondaryBrush"),
                    Margin = new Thickness(0, 0, 8, 0),
                    VerticalAlignment = VerticalAlignment.Center
                };
                Grid.SetColumn(glyph, 0);
                row.Children.Add(glyph);
            }

            var titleTb = new TextBlock
            {
                Text = item.Title,
                Foreground = item.Enabled ? (Brush)FindResource("TextPrimaryBrush") : (Brush)FindResource("TextMutedBrush"),
                TextTrimming = TextTrimming.CharacterEllipsis,
                VerticalAlignment = VerticalAlignment.Center
            };
            Grid.SetColumn(titleTb, 1);
            row.Children.Add(titleTb);

            var statusText = !item.Enabled ? "Off" : item.Rules.ModifierKey switch
            {
                "ctrl" => "Ctrl",
                "alt" => "Alt",
                "ctrl_alt" => "Ctrl+Alt",
                _ => ""
            };
            if (!string.IsNullOrEmpty(statusText))
            {
                var badge = new TextBlock
                {
                    Text = statusText,
                    FontSize = 10.5,
                    Foreground = item.Enabled ? (Brush)FindResource("AccentBrush") : (Brush)FindResource("TextMutedBrush"),
                    Margin = new Thickness(6, 0, 0, 0),
                    VerticalAlignment = VerticalAlignment.Center
                };
                Grid.SetColumn(badge, 2);
                row.Children.Add(badge);
            }

            var lbi = new ListBoxItem { Content = row, Tag = item.Id };
            BuiltInList.Items.Add(lbi);
            if (item.Id == prevId) toSelect = lbi;
        }

        if (toSelect != null)
        {
            BuiltInList.SelectedItem = toSelect;
        }
        else if (BuiltInList.Items.Count > 0 && _selectedBuiltIn == null)
        {
            BuiltInList.SelectedIndex = 0;
        }
    }

    private void BuiltInSearchBox_TextChanged(object sender, TextChangedEventArgs e) => RefreshBuiltInCommands();

    private void BuiltInList_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        if (BuiltInList.SelectedItem is not ListBoxItem lbi || lbi.Tag is not string id)
        {
            _selectedBuiltIn = null;
            BuiltInEditorPanel.IsEnabled = false;
            return;
        }
        _selectedBuiltIn = _config.Items.FirstOrDefault(i => i.Id == id);
        if (_selectedBuiltIn == null) return;

        BuiltInEditorPanel.IsEnabled = true;
        BuiltInEditorHeader.Text = _selectedBuiltIn.Title;
        BuiltInActionBadge.Text = string.IsNullOrWhiteSpace(_selectedBuiltIn.BuiltInAction) ? "builtin" : _selectedBuiltIn.BuiltInAction;
        BuiltInEnabledChk.IsChecked = _selectedBuiltIn.Enabled;
        BuiltInTitleBox.Text = _selectedBuiltIn.Title;
        BuiltInDescBox.Text = _selectedBuiltIn.Description;
        SelectComboByTag(BuiltInCategoryCombo, _selectedBuiltIn.ParentId);
        BuiltInIconBox.Text = _selectedBuiltIn.Icon;
        BuiltInIconPreview.Source = IconPickerService.LoadIconPreview(_selectedBuiltIn.Icon, _config.Appearance.IconTheme);
        BuiltInShowFilesChk.IsChecked = _selectedBuiltIn.Rules.ShowOnFiles;
        BuiltInShowFoldersChk.IsChecked = _selectedBuiltIn.Rules.ShowOnFolders;
        BuiltInShowBgChk.IsChecked = _selectedBuiltIn.Rules.ShowOnBackground;
        BuiltInAllowMultiChk.IsChecked = _selectedBuiltIn.Rules.AllowMultiSelect;
        SelectComboByTag(BuiltInModifierCombo, _selectedBuiltIn.Rules.ModifierKey);
        BuiltInExtsBox.Text = string.Join(", ", _selectedBuiltIn.Rules.Extensions);

        foreach (CheckBox chk in BuiltInCategoriesPanel.Children.OfType<CheckBox>())
        {
            string cat = chk.Tag as string ?? "";
            chk.IsChecked = _selectedBuiltIn.Rules.FileCategories.Contains(cat, StringComparer.OrdinalIgnoreCase);
        }
    }

    private void BuiltInIconBox_TextChanged(object sender, TextChangedEventArgs e)
    {
        if (BuiltInIconPreview != null)
        {
            BuiltInIconPreview.Source = IconPickerService.LoadIconPreview(BuiltInIconBox.Text, _config.Appearance.IconTheme);
        }
    }

    private void BuiltInPickIcon_Click(object sender, RoutedEventArgs e)
    {
        if (_selectedBuiltIn == null) return;
        var picked = IconPickerService.PickIcon(this, BuiltInIconBox.Text);
        if (picked != null)
        {
            BuiltInIconBox.Text = picked;
        }
    }

    private void BuiltInResetIcon_Click(object sender, RoutedEventArgs e)
    {
        if (_selectedBuiltIn == null) return;
        var defItem = ConfigService.CreateDefaultConfig().Items.FirstOrDefault(i => i.Id == _selectedBuiltIn.Id);
        if (defItem != null)
        {
            BuiltInIconBox.Text = defItem.Icon;
        }
    }

    private void BuiltInResetItem_Click(object sender, RoutedEventArgs e)
    {
        if (_selectedBuiltIn == null) return;
        var defItem = ConfigService.CreateDefaultConfig().Items.FirstOrDefault(i => i.Id == _selectedBuiltIn.Id);
        if (defItem == null) return;

        _selectedBuiltIn.Enabled = defItem.Enabled;
        _selectedBuiltIn.Title = defItem.Title;
        _selectedBuiltIn.Description = defItem.Description;
        _selectedBuiltIn.Icon = defItem.Icon;
        _selectedBuiltIn.ParentId = defItem.ParentId;
        _selectedBuiltIn.Rules = defItem.Rules;

        SaveConfigWithFeedback($"Restored defaults for '{_selectedBuiltIn.Title}'");
        RefreshBuiltInCommands();
        RefreshDesignerList();
        RefreshRulesCommandList();
    }

    private void BuiltInSave_Click(object sender, RoutedEventArgs e)
    {
        if (_selectedBuiltIn == null) return;
        _selectedBuiltIn.Enabled = BuiltInEnabledChk.IsChecked == true;
        _selectedBuiltIn.Title = string.IsNullOrWhiteSpace(BuiltInTitleBox.Text) ? _selectedBuiltIn.Title : BuiltInTitleBox.Text.Trim();
        _selectedBuiltIn.Description = BuiltInDescBox.Text.Trim();
        _selectedBuiltIn.ParentId = GetSelectedComboTag(BuiltInCategoryCombo, "");
        _selectedBuiltIn.Icon = BuiltInIconBox.Text.Trim();
        _selectedBuiltIn.Rules.ShowOnFiles = BuiltInShowFilesChk.IsChecked == true;
        _selectedBuiltIn.Rules.ShowOnFolders = BuiltInShowFoldersChk.IsChecked == true;
        _selectedBuiltIn.Rules.ShowOnBackground = BuiltInShowBgChk.IsChecked == true;
        _selectedBuiltIn.Rules.AllowMultiSelect = BuiltInAllowMultiChk.IsChecked == true;
        _selectedBuiltIn.Rules.ModifierKey = GetSelectedComboTag(BuiltInModifierCombo, "none");
        _selectedBuiltIn.Rules.FileCategories = BuiltInCategoriesPanel.Children
            .OfType<CheckBox>()
            .Where(c => c.IsChecked == true && c.Tag is string)
            .Select(c => (string)c.Tag)
            .ToList();
        _selectedBuiltIn.Rules.Extensions = BuiltInExtsBox.Text
            .Split([',', ';', ' '], StringSplitOptions.RemoveEmptyEntries)
            .Select(x => x.StartsWith('.') ? x.ToLowerInvariant() : "." + x.ToLowerInvariant())
            .Distinct()
            .ToList();

        BuiltInEditorHeader.Text = _selectedBuiltIn.Title;
        SaveConfigWithFeedback($"Saved '{_selectedBuiltIn.Title}'");
        RefreshBuiltInCommands();
        RefreshDesignerList();
        RefreshRulesCommandList();
    }

    // =========================================================================
    // 4. Custom Commands
    // =========================================================================

    private void RefreshCustomCommandsList()
    {
        string? prevId = _selectedCustom?.Id;
        CustomList.Items.Clear();

        CustomCategoryCombo.Items.Clear();
        CustomCategoryCombo.Items.Add(new ComboBoxItem { Content = "(Root Level)", Tag = "" });
        foreach (var cat in _config.Items.Where(i => i.Kind == "category"))
        {
            CustomCategoryCombo.Items.Add(new ComboBoxItem { Content = cat.Title, Tag = cat.Id });
        }
        foreach (var cmd in _config.Items.Where(i => i.Kind == "command" && string.IsNullOrEmpty(i.ParentId) && i.Id != prevId))
        {
            CustomCategoryCombo.Items.Add(new ComboBoxItem { Content = $"{cmd.Title} (Command Submenu)", Tag = cmd.Id });
        }

        foreach (var item in _config.Items.Where(i => !i.BuiltIn && i.Kind == "command").OrderBy(i => i.Order))
        {
            var lbi = new ListBoxItem { Content = item.Title, Tag = item.Id };
            CustomList.Items.Add(lbi);
            if (item.Id == prevId) CustomList.SelectedItem = lbi;
        }
    }

    private void CustomList_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        if (CustomList.SelectedItem is not ListBoxItem lbi || lbi.Tag is not string id)
        {
            _selectedCustom = null;
            CustomEditorPanel.IsEnabled = false;
            return;
        }
        _selectedCustom = _config.Items.FirstOrDefault(i => i.Id == id);
        if (_selectedCustom == null) return;

        CustomEditorPanel.IsEnabled = true;
        CustomTitleBox.Text = _selectedCustom.Title;
        SelectComboByTag(CustomRunnerTypeCombo, _selectedCustom.Runner.Type);
        CustomExeBox.Text = _selectedCustom.Runner.Executable;
        CustomArgsBox.Text = _selectedCustom.Runner.Arguments;
        SelectComboByTag(CustomVisibilityCombo, _selectedCustom.Runner.ConsoleVisibility);
        SelectComboByTag(CustomWorkDirCombo, _selectedCustom.Runner.WorkingDirectoryMode);
        SelectComboByTag(CustomCategoryCombo, _selectedCustom.ParentId);
        CustomIconBox.Text = _selectedCustom.Icon;
        CustomIconPreview.Source = IconPickerService.LoadIconPreview(_selectedCustom.Icon, _config.Appearance.IconTheme);
        CustomShowFilesChk.IsChecked = _selectedCustom.Rules.ShowOnFiles;
        CustomShowFoldersChk.IsChecked = _selectedCustom.Rules.ShowOnFolders;
        CustomShowBgChk.IsChecked = _selectedCustom.Rules.ShowOnBackground;
        CustomAdminChk.IsChecked = _selectedCustom.Runner.RunAsAdmin;
        CustomLogChk.IsChecked = _selectedCustom.Runner.LogOutput;
        CustomExtsBox.Text = string.Join(", ", _selectedCustom.Rules.Extensions);
        SelectComboByTag(CustomModifierCombo, _selectedCustom.Rules.ModifierKey);
    }

    private void AddCustomCommand_Click(object sender, RoutedEventArgs e)
    {
        var cmd = new MenuItemConfig
        {
            Id = "custom." + Guid.NewGuid().ToString("N")[..8],
            Kind = "command",
            BuiltIn = false,
            Enabled = true,
            Title = "New Custom Command",
            Icon = PickRandomColorfulIcon(),
            Order = _config.Items.Count,
            Runner = new RunnerConfig { Type = "powershell", Executable = "Write-Host 'Selected:' {path}", ConsoleVisibility = "show" },
            Rules = new ContextRulesConfig { ShowOnFiles = true, ShowOnFolders = true, ShowOnBackground = true }
        };
        _config.Items.Add(cmd);
        _selectedCustom = cmd;
        SaveConfigWithFeedback("Created custom command");
        RefreshCustomCommandsList();
        RefreshRulesCommandList();
    }

    private void CustomSave_Click(object sender, RoutedEventArgs e)
    {
        if (_selectedCustom == null) return;
        _selectedCustom.Title = string.IsNullOrWhiteSpace(CustomTitleBox.Text) ? "Untitled Command" : CustomTitleBox.Text.Trim();
        _selectedCustom.Runner.Type = GetSelectedComboTag(CustomRunnerTypeCombo, "executable");
        _selectedCustom.Runner.Executable = CustomExeBox.Text.Trim();
        _selectedCustom.Runner.Arguments = CustomArgsBox.Text.Trim();
        _selectedCustom.Runner.ConsoleVisibility = GetSelectedComboTag(CustomVisibilityCombo, "default");
        _selectedCustom.Runner.WorkingDirectoryMode = GetSelectedComboTag(CustomWorkDirCombo, "target");
        _selectedCustom.ParentId = GetSelectedComboTag(CustomCategoryCombo, "");
        _selectedCustom.Icon = CustomIconBox.Text.Trim();
        _selectedCustom.Rules.ShowOnFiles = CustomShowFilesChk.IsChecked == true;
        _selectedCustom.Rules.ShowOnFolders = CustomShowFoldersChk.IsChecked == true;
        _selectedCustom.Rules.ShowOnBackground = CustomShowBgChk.IsChecked == true;
        _selectedCustom.Runner.RunAsAdmin = CustomAdminChk.IsChecked == true;
        _selectedCustom.Runner.LogOutput = CustomLogChk.IsChecked == true;
        _selectedCustom.Rules.Extensions = CustomExtsBox.Text
            .Split([',', ';', ' '], StringSplitOptions.RemoveEmptyEntries)
            .Select(x => x.StartsWith('.') ? x.ToLowerInvariant() : "." + x.ToLowerInvariant())
            .Distinct()
            .ToList();
        _selectedCustom.Rules.ModifierKey = GetSelectedComboTag(CustomModifierCombo, "none");

        SaveConfigWithFeedback("Saved custom command");
        RefreshCustomCommandsList();
        RefreshDesignerList();
        RefreshRulesCommandList();
    }

    private void CustomDelete_Click(object sender, RoutedEventArgs e)
    {
        if (_selectedCustom == null) return;
        if (!DarkDialog.Confirm(this, "Delete Custom Command", $"Delete '{_selectedCustom.Title}'?")) return;
        _config.Items.Remove(_selectedCustom);
        _selectedCustom = null;
        CustomEditorPanel.IsEnabled = false;
        SaveConfigWithFeedback("Deleted custom command");
        RefreshCustomCommandsList();
        RefreshDesignerList();
        RefreshRulesCommandList();
    }

    private async void CustomTestRun_Click(object sender, RoutedEventArgs e)
    {
        if (_selectedCustom == null) return;
        CustomSave_Click(sender, e);
        var (ok, msg) = await ConfigService.RunHostActionAsync($"--invoke \"{_selectedCustom.Id}\" --target \"{Environment.GetFolderPath(Environment.SpecialFolder.Desktop)}\" --folder");
        RefreshLogs();
        if (!ok) DarkDialog.ShowInfo(this, "Test Run Result", msg);
    }

    private void CustomBrowseExe_Click(object sender, RoutedEventArgs e)
    {
        var dlg = new OpenFileDialog { Filter = "Executables & Scripts|*.exe;*.ps1;*.bat;*.cmd|All Files|*.*" };
        if (dlg.ShowDialog() == true)
        {
            CustomExeBox.Text = dlg.FileName;
            if (dlg.FileName.EndsWith(".exe", StringComparison.OrdinalIgnoreCase) &&
                (string.IsNullOrWhiteSpace(CustomIconBox.Text) ||
                 ColorfulRandomIcons.Any(i => string.Equals(i, CustomIconBox.Text.Trim(), StringComparison.OrdinalIgnoreCase))))
            {
                CustomIconBox.Text = dlg.FileName + ",0";
            }
        }
    }

    private void CustomRandomIcon_Click(object sender, RoutedEventArgs e)
    {
        CustomIconBox.Text = PickRandomColorfulIcon(CustomIconBox.Text.Trim());
    }

    private void CustomIconBox_TextChanged(object sender, TextChangedEventArgs e)
    {
        if (CustomIconPreview != null)
        {
            CustomIconPreview.Source = IconPickerService.LoadIconPreview(CustomIconBox.Text, _config.Appearance.IconTheme);
        }
    }

    private void CustomBrowseIcon_Click(object sender, RoutedEventArgs e)
    {
        var picked = IconPickerService.PickIcon(this, CustomIconBox.Text);
        if (picked != null) CustomIconBox.Text = picked;
    }

    // =========================================================================
    // 5. Execution & 6. Appearance
    // =========================================================================

    private void LoadExecutionFields()
    {
        SelectComboByTag(ExecDefaultVisCombo, _config.Execution.DefaultConsoleVisibility);
        SelectComboByTag(ExecPsCombo, _config.Execution.DefaultPowerShell);
        ExecWtProfileBox.Text = _config.Execution.DefaultTerminalProfile;
        ExecTimeoutBox.Text = _config.Execution.DefaultTimeoutSeconds.ToString();
        ExecEnableLogChk.IsChecked = _config.Execution.EnableExecutionLogging;
        ExecLogHiddenChk.IsChecked = _config.Execution.LogHiddenCommandOutput;
        ExecNotifyErrChk.IsChecked = _config.Execution.NotifyOnHiddenError;
    }

    private void SaveExecution_Click(object sender, RoutedEventArgs e)
    {
        _config.Execution.DefaultConsoleVisibility = GetSelectedComboTag(ExecDefaultVisCombo, "show");
        _config.Execution.DefaultPowerShell = GetSelectedComboTag(ExecPsCombo, "auto");
        _config.Execution.DefaultTerminalProfile = ExecWtProfileBox.Text.Trim();
        if (int.TryParse(ExecTimeoutBox.Text, out int t) && t > 0) _config.Execution.DefaultTimeoutSeconds = t;
        _config.Execution.EnableExecutionLogging = ExecEnableLogChk.IsChecked == true;
        _config.Execution.LogHiddenCommandOutput = ExecLogHiddenChk.IsChecked == true;
        _config.Execution.NotifyOnHiddenError = ExecNotifyErrChk.IsChecked == true;
        SaveConfigWithFeedback("Saved execution settings");
    }

    private void LoadAppearanceFields()
    {
        AppRootTitleBox.Text = _config.Appearance.RootMenuTitle;
        AppRootIconBox.Text = _config.Appearance.RootMenuIcon;
        AppRootIconPreview.Source = IconPickerService.LoadIconPreview(_config.Appearance.RootMenuIcon, _config.Appearance.IconTheme);
        SelectComboByTag(AppIconThemeCombo, _config.Appearance.IconTheme);
        SelectComboByTag(AppSubmenuModeCombo, _config.Appearance.ModernSubmenuMode);
        AppShowIconsChk.IsChecked = _config.Appearance.ShowIcons;
    }

    private void AppRootIconBox_TextChanged(object sender, TextChangedEventArgs e)
    {
        if (AppRootIconPreview != null)
        {
            AppRootIconPreview.Source = IconPickerService.LoadIconPreview(AppRootIconBox.Text, _config.Appearance.IconTheme);
        }
    }

    private void AppPickRootIcon_Click(object sender, RoutedEventArgs e)
    {
        var picked = IconPickerService.PickIcon(this, AppRootIconBox.Text);
        if (picked != null) AppRootIconBox.Text = picked;
    }

    private void SaveAppearance_Click(object sender, RoutedEventArgs e)
    {
        _config.Appearance.RootMenuTitle = string.IsNullOrWhiteSpace(AppRootTitleBox.Text) ? "xMenuForge" : AppRootTitleBox.Text.Trim();
        _config.Appearance.RootMenuIcon = string.IsNullOrWhiteSpace(AppRootIconBox.Text) ? @"Icons\ICON.ico" : AppRootIconBox.Text.Trim();
        _config.Appearance.IconTheme = GetSelectedComboTag(AppIconThemeCombo, "auto");
        _config.Appearance.ModernSubmenuMode = GetSelectedComboTag(AppSubmenuModeCombo, "direct");
        _config.Appearance.ShowIcons = AppShowIconsChk.IsChecked == true;
        SaveConfigWithFeedback("Saved appearance settings");
    }

    // =========================================================================
    // 7. Context Rules
    // =========================================================================

    private void BuildCategoryRuleCheckboxes()
    {
        RuleCategoriesPanel.Children.Clear();
        BuiltInCategoriesPanel.Children.Clear();
        foreach (var cat in ConfigService.AllFileCategories)
        {
            RuleCategoriesPanel.Children.Add(new CheckBox
            {
                Content = cat,
                Tag = cat,
                Margin = new Thickness(0, 0, 16, 8)
            });
            BuiltInCategoriesPanel.Children.Add(new CheckBox
            {
                Content = cat,
                Tag = cat,
                Margin = new Thickness(0, 0, 16, 8)
            });
        }
    }

    private void RefreshRulesCommandList()
    {
        string? prevId = _selectedRuleCmd?.Id;
        RulesCommandList.Items.Clear();
        foreach (var item in _config.Items.Where(i => i.Kind is "command" or "category").OrderBy(i => i.Order))
        {
            string label = item.Kind == "category" ? $"[Category] {item.Title}" : item.Title;
            var lbi = new ListBoxItem { Content = label, Tag = item.Id };
            RulesCommandList.Items.Add(lbi);
            if (item.Id == prevId) RulesCommandList.SelectedItem = lbi;
        }
    }

    private void RulesCommandList_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        if (RulesCommandList.SelectedItem is not ListBoxItem lbi || lbi.Tag is not string id)
        {
            _selectedRuleCmd = null;
            RulesEditorPanel.IsEnabled = false;
            return;
        }
        _selectedRuleCmd = _config.Items.FirstOrDefault(i => i.Id == id);
        if (_selectedRuleCmd == null) return;

        RulesEditorPanel.IsEnabled = true;
        RulesSelectedTitle.Text = _selectedRuleCmd.Title;
        RuleFilesChk.IsChecked = _selectedRuleCmd.Rules.ShowOnFiles;
        RuleFoldersChk.IsChecked = _selectedRuleCmd.Rules.ShowOnFolders;
        RuleBgChk.IsChecked = _selectedRuleCmd.Rules.ShowOnBackground;
        RuleMultiChk.IsChecked = _selectedRuleCmd.Rules.AllowMultiSelect;
        SelectComboByTag(RuleModifierCombo, _selectedRuleCmd.Rules.ModifierKey);
        RuleExtensionsBox.Text = string.Join(", ", _selectedRuleCmd.Rules.Extensions);

        foreach (CheckBox chk in RuleCategoriesPanel.Children.OfType<CheckBox>())
        {
            string cat = chk.Tag as string ?? "";
            chk.IsChecked = _selectedRuleCmd.Rules.FileCategories.Contains(cat, StringComparer.OrdinalIgnoreCase);
        }
    }

    private void SaveContextRules_Click(object sender, RoutedEventArgs e)
    {
        if (_selectedRuleCmd == null) return;
        _selectedRuleCmd.Rules.ShowOnFiles = RuleFilesChk.IsChecked == true;
        _selectedRuleCmd.Rules.ShowOnFolders = RuleFoldersChk.IsChecked == true;
        _selectedRuleCmd.Rules.ShowOnBackground = RuleBgChk.IsChecked == true;
        _selectedRuleCmd.Rules.AllowMultiSelect = RuleMultiChk.IsChecked == true;
        _selectedRuleCmd.Rules.ModifierKey = GetSelectedComboTag(RuleModifierCombo, "none");
        _selectedRuleCmd.Rules.FileCategories = RuleCategoriesPanel.Children
            .OfType<CheckBox>()
            .Where(c => c.IsChecked == true && c.Tag is string)
            .Select(c => (string)c.Tag)
            .ToList();
        _selectedRuleCmd.Rules.Extensions = RuleExtensionsBox.Text
            .Split([',', ';', ' '], StringSplitOptions.RemoveEmptyEntries)
            .Select(x => x.StartsWith('.') ? x.ToLowerInvariant() : "." + x.ToLowerInvariant())
            .Distinct()
            .ToList();

        SaveConfigWithFeedback($"Saved rules for '{_selectedRuleCmd.Title}'");
        RefreshBuiltInCommands();
    }

    // =========================================================================
    // 8. Integrations & 9. Diagnostics
    // =========================================================================

    private void LoadIntegrationsFields()
    {
        IntegModernChk.IsChecked = _config.Integrations.ModernContextMenuEnabled;
        IntegClassicChk.IsChecked = _config.Integrations.ClassicContextMenuEnabled;
    }

    private async void RegisterExplorer_Click(object sender, RoutedEventArgs e)
    {
        _config.Integrations.ModernContextMenuEnabled = IntegModernChk.IsChecked == true;
        _config.Integrations.ClassicContextMenuEnabled = IntegClassicChk.IsChecked == true;
        SaveConfigWithFeedback("Saved integration preferences");

        string args = "--register";
        if (_config.Integrations.ClassicContextMenuEnabled) args += " --classic";

        var (ok, msg) = await ConfigService.RunHostActionAsync(args);
        await RefreshHealthAsync();
        DarkDialog.ShowInfo(this, ok ? "Registration Complete" : "Registration Failed", msg);
    }

    private async void UnregisterExplorer_Click(object sender, RoutedEventArgs e)
    {
        if (!DarkDialog.Confirm(this, "Unregister Explorer Integration", "Remove xMenuForge from Windows Explorer? Your settings and custom commands will be preserved."))
            return;
        var (ok, msg) = await ConfigService.RunHostActionAsync("--unregister");
        await RefreshHealthAsync();
        DarkDialog.ShowInfo(this, ok ? "Unregistered" : "Unregister Error", msg);
    }

    private void RestartExplorer_Click(object sender, RoutedEventArgs e)
    {
        if (!DarkDialog.Confirm(this, "Restart Explorer", "Restart Windows Explorer now so menu changes take effect immediately?"))
            return;
        ConfigService.RestartExplorer();
    }

    private async Task RefreshHealthAsync()
    {
        var h = await ConfigService.QueryHealthAsync();
        bool healthy = h.ModernPackageRegistered && h.ShellDllExists && h.HostExeExists;

        SidebarStatusDot.Fill = healthy ? (Brush)FindResource("SuccessBrush") : (Brush)FindResource("WarningBrush");
        SidebarStatusLabel.Text = healthy ? "Explorer Active" : "Not Registered";
        OverviewRegStatus.Text = healthy ? "Registered" : "Needs Registration";
        OverviewRegDetail.Text = healthy ? h.PackageFullName : "Click 'Register / Repair Explorer' to activate";

        HealthChecksPanel.Children.Clear();
        void AddCheck(string label, bool ok, string detail)
        {
            var sp = new StackPanel { Orientation = Orientation.Horizontal, Margin = new Thickness(0, 3, 0, 3) };
            sp.Children.Add(new TextBlock
            {
                Text = ok ? "\uE73E" : "\uE711",
                FontFamily = new FontFamily("Segoe Fluent Icons, Segoe MDL2 Assets"),
                Foreground = ok ? (Brush)FindResource("SuccessBrush") : (Brush)FindResource("DangerBrush"),
                Margin = new Thickness(0, 0, 10, 0),
                VerticalAlignment = VerticalAlignment.Center
            });
            sp.Children.Add(new TextBlock { Text = label, FontWeight = FontWeights.SemiBold, Width = 230 });
            sp.Children.Add(new TextBlock { Text = detail, Foreground = (Brush)FindResource("TextSecondaryBrush") });
            HealthChecksPanel.Children.Add(sp);
        }

        AddCheck("Modern Sparse Package", h.ModernPackageRegistered, h.ModernPackageRegistered ? h.PackageFullName : "Not registered");
        AddCheck("Modern COM Registration", h.ModernComRegistered, h.ModernComRegistered ? "HKCU CLSID registered" : "Missing");
        AddCheck("Classic Context Menu", h.ClassicHandlersRegistered, h.ClassicHandlersRegistered ? "Enabled & registered" : "Disabled");
        AddCheck("Native Binaries", h.ShellDllExists && h.HostExeExists && h.ManifestExists, h.InstallDirectory);
        AddCheck("Configuration File", h.ConfigExists, ConfigService.ConfigPath);
    }

    private async void RefreshHealth_Click(object sender, RoutedEventArgs e) => await RefreshHealthAsync();

    private void OpenDataFolder_Click(object sender, RoutedEventArgs e)
    {
        Process.Start(new ProcessStartInfo("explorer.exe", ConfigService.AppDataDir) { UseShellExecute = true });
    }

    private void ResetDefaults_Click(object sender, RoutedEventArgs e)
    {
        if (!DarkDialog.Confirm(this, "Reset to Defaults", "Replace your current menu layout with the clean xMenuForge defaults? A backup will be saved to config.json.bak."))
            return;
        if (File.Exists(ConfigService.ConfigPath))
            File.Copy(ConfigService.ConfigPath, ConfigService.ConfigPath + ".bak", overwrite: true);
        _config = ConfigService.CreateDefaultConfig();
        SaveConfigWithFeedback("Reset to clean defaults");
        RefreshAllViews();
    }

    private void ExportConfig_Click(object sender, RoutedEventArgs e)
    {
        ConfigService.Save(_config);
        var dlg = new SaveFileDialog
        {
            Title = "Backup xMenuForge Settings",
            FileName = "xMenuForge-backup.json",
            Filter = "JSON Backup Files|*.json|All Files|*.*"
        };
        if (dlg.ShowDialog() == true)
        {
            File.Copy(ConfigService.ConfigPath, dlg.FileName, overwrite: true);
            DarkDialog.ShowInfo(this, "Backup Saved", $"Your xMenuForge settings were backed up to:\n{dlg.FileName}");
        }
    }

    private void ImportBackup_Click(object sender, RoutedEventArgs e)
    {
        var dlg = new OpenFileDialog
        {
            Title = "Restore xMenuForge Settings Backup",
            Filter = "JSON Backup Files|*.json|All Files|*.*"
        };
        if (dlg.ShowDialog() != true) return;

        var restored = ConfigService.LoadFromFile(dlg.FileName);
        if (restored == null || restored.Items.Count == 0)
        {
            DarkDialog.ShowInfo(this, "Invalid Backup", "The selected file is not a valid xMenuForge configuration backup.");
            return;
        }

        if (!DarkDialog.Confirm(this, "Restore Settings Backup",
            $"Restore {restored.Items.Count} item(s) and all preferences from:\n{Path.GetFileName(dlg.FileName)}?\n\nYour current settings will be saved to config.json.bak first."))
            return;

        if (File.Exists(ConfigService.ConfigPath))
            File.Copy(ConfigService.ConfigPath, ConfigService.ConfigPath + ".bak", overwrite: true);

        _config = restored;
        SaveConfigWithFeedback("Restored settings from backup");
        RefreshAllViews();
        DarkDialog.ShowInfo(this, "Backup Restored", $"Restored {restored.Items.Count} item(s) from backup.");
    }

    private void ClearLogs_Click(object sender, RoutedEventArgs e)
    {
        if (File.Exists(ConfigService.ExecutionLogPath)) File.Delete(ConfigService.ExecutionLogPath);
        RefreshLogs();
    }

    // =========================================================================
    // Helpers
    // =========================================================================

    private static void SelectComboByTag(ComboBox combo, string tag)
    {
        foreach (ComboBoxItem item in combo.Items.OfType<ComboBoxItem>())
        {
            if (string.Equals(item.Tag as string, tag, StringComparison.OrdinalIgnoreCase))
            {
                combo.SelectedItem = item;
                return;
            }
        }
        if (combo.Items.Count > 0) combo.SelectedIndex = 0;
    }

    private static string GetSelectedComboTag(ComboBox combo, string fallback)
    {
        return (combo.SelectedItem as ComboBoxItem)?.Tag as string ?? fallback;
    }
}
