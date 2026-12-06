// The title bar of the main window: the application mark, the project commands (New, Open with its recent projects, Save with
// Save as), the project title and the indicators of a read-only project and of a validation report. The window drags by the
// parts of the bar that hold no control. The commands are those of Session/ProjectCommands.cs, the ones the shortcuts and the
// Home page use. Thread: the UI thread.
using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Linq;
using Loomora.WinUI.Session;
using Microsoft.UI;
using Microsoft.UI.Input;
using Microsoft.UI.Windowing;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Automation;
using Microsoft.UI.Xaml.Automation.Peers;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Media;

namespace Loomora.WinUI.Prototype;

public sealed partial class ShellTitleBar : UserControl
{
    // The most recent projects the Open arrow lists.
    private const int RecentMenuRows = 8;

    // The title typed in the box reaches the session one change at a time: the latest text waits while one
    // is being applied (the first edit of an opened project creates its editor on a worker thread).
    private bool _syncing;
    private bool _titleWorking;
    private string? _pendingTitle;
    private AppWindow? _window;

    private static ProjectSession Session => ProjectState.Session;

    public ShellTitleBar()
    {
        InitializeComponent();
        StatusPanel.Children.Clear();
        DrawLogo();
        Loaded += (sender, e) =>
        {
            ProjectState.Changed -= State_Changed;
            ProjectState.Changed += State_Changed;
            Session.ReportChanged -= State_Changed;
            Session.ReportChanged += State_Changed;
            UpdateInset();
            Refresh();
            SetPassthroughRegions();
        };
        Unloaded += (sender, e) =>
        {
            ProjectState.Changed -= State_Changed;
            Session.ReportChanged -= State_Changed;
        };
        SizeChanged += (sender, e) => SetPassthroughRegions();
        LayoutUpdated += (sender, e) => SetPassthroughRegions();
        Refresh();
    }

    // The element the window drags by (Window.SetTitleBar).
    internal FrameworkElement DragBar => Bar;

    // Joins the bar to its window: the room the caption buttons take on the right, and the regions that stay clickable.
    internal void Attach(AppWindow window)
    {
        _window = window;
        window.Changed += (sender, args) => UpdateInset();
        UpdateInset();
    }

    private void UpdateInset()
    {
        if (_window == null || XamlRoot == null)
            return;
        InsetColumn.Width = new GridLength(_window.TitleBar.RightInset / XamlRoot.RasterizationScale);
    }

    private void State_Changed(object? sender, EventArgs e) => Refresh();

    // The state of every control from the session: Save and Save as (disabled for no project and for a light project, with
    // the reason as help text), the mode of Save in its help text and its tooltip, the title, and the two indicators.
    private void Refresh()
    {
        if (!_titleWorking)
            ShowTitle(Session.HasProject ? Session.Title : string.Empty);
        string? reason = ProjectCommands.SaveDisabledReason();
        SaveButton.IsEnabled = reason == null;
        SaveAsButton.IsEnabled = reason == null;
        AutomationProperties.SetHelpText(SaveButton, ProjectCommands.SaveHelpText());
        ToolTipService.SetToolTip(SaveButton, ProjectCommands.SaveToolTip());
        AutomationProperties.SetHelpText(SaveAsButton, reason ?? "Saves the project to a file of your choice, which becomes its file.");
        ToolTipService.SetToolTip(SaveAsButton, "Save as… (Ctrl+Shift+S)");

        string? titleReason = !Session.HasProject
            ? "There is no project to rename. Create or open a project first."
            : ReadOnly.Reason(Session);
        TitleBox.IsEnabled = titleReason == null;
        AutomationProperties.SetHelpText(TitleBox, titleReason ?? string.Empty);
        UnsavedDot.Visibility = Session.HasProject && ProjectState.IsDirty ? Visibility.Visible : Visibility.Collapsed;

        SetShown(ReadOnlyButton, Session.IsReadOnly);
        if (Session.IsReadOnly)
        {
            ToolTipService.SetToolTip(ReadOnlyButton, Session.ReadOnlyReason);
            AutomationProperties.SetHelpText(ReadOnlyButton, Session.ReadOnlyReason ?? string.Empty);
        }
        SetShown(ReportButton, ReportIsShown());
        SetPassthroughRegions();
    }

    // Puts an indicator in the bar or takes it out.
    private void SetShown(Button button, bool shown)
    {
        bool present = StatusPanel.Children.Contains(button);
        if (shown && !present)
            StatusPanel.Children.Add(button);
        else if (!shown && present)
            StatusPanel.Children.Remove(button);
    }

    // The warning icon is shown while the last report is worth a look and concerns the project that is open (or a failed Open).
    private static bool ReportIsShown()
    {
        SessionReport? report = Session.LastReport;
        return report != null && ReportText.Concerns(report, Session.Path) &&
               ReportText.Build(report).IsWorthShowing(Session.IsLight);
    }

    // Puts the session title in the box without it counting as an edit of the person.
    private void ShowTitle(string title)
    {
        if (TitleBox.Text == title)
            return;
        _syncing = true;
        try
        {
            TitleBox.Text = title;
        }
        finally
        {
            _syncing = false;
        }
    }

    // A change of the box is a change of the project title (loomora_editor_set_title through the session, which sets the dirty
    // flag only when the call works). A refused change shows its message and the box goes back to the title the project still has.
    private async void TitleBox_TextChanged(object sender, TextChangedEventArgs e)
    {
        if (_syncing || !Session.HasProject)
            return;
        string text = TitleBox.Text;
        if (text == Session.Title)
            return;
        _pendingTitle = text;
        if (_titleWorking)
            return;
        _titleWorking = true;
        try
        {
            while (_pendingTitle != null)
            {
                string next = _pendingTitle;
                _pendingTitle = null;
                if (next == Session.Title)
                    continue;
                SessionResult result = await Session.SetTitleAsync(next);
                if (!result.Succeeded)
                {
                    _pendingTitle = null;
                    Notice.Error("Change of the project title", result.Reason, result.Unchanged,
                                 "Change the title again when the project is ready.");
                }
            }
        }
        finally
        {
            _titleWorking = false;
            Refresh();
        }
    }

    private async void New_Click(object sender, RoutedEventArgs e) => await ProjectCommands.NewAsync();

    private async void Open_Click(object sender, RoutedEventArgs e) => await ProjectCommands.OpenAsync();

    private async void Save_Click(object sender, RoutedEventArgs e) => await ProjectCommands.SaveAsync();

    private async void SaveAs_Click(object sender, RoutedEventArgs e) => await ProjectCommands.SaveAsAsync();

    private void ReadOnly_Click(object sender, RoutedEventArgs e) =>
        ShellWindow.Current?.Notify((Session.ReadOnlyReason ?? "This project is read-only.") +
                                    " You can look at it and use it, but not change it. Use Export to make a copy.");

    private async void Report_Click(object sender, RoutedEventArgs e)
    {
        if (ShellWindow.Current is ShellWindow shell)
            await shell.ShowReportAsync();
    }

    // The Open arrow: the recent projects whose file exists, the most recent first, each with its thumbnail. The items are made
    // each time the menu opens, so they follow the list.
    private void RecentFlyout_Opening(object? sender, object e)
    {
        RecentFlyout.Items.Clear();
        List<RecentEntry> entries = Session.RecentProjects.Entries.Where(entry => File.Exists(entry.Path)).Take(RecentMenuRows).ToList();
        if (entries.Count == 0)
        {
            MenuFlyoutItem none = new MenuFlyoutItem { Text = "No recent project", IsEnabled = false };
            AutomationProperties.SetAutomationId(none, "project.no-recent-menu-item");
            AutomationProperties.SetName(none, "No recent project");
            AutomationProperties.SetHelpText(none, "No project has been opened yet on this device.");
            RecentFlyout.Items.Add(none);
            return;
        }
        for (int i = 0; i < entries.Count; i++)
        {
            RecentEntry entry = entries[i];
            string title = Path.GetFileNameWithoutExtension(entry.Path);
            MenuFlyoutItem item = new MenuFlyoutItem { Text = title, Tag = entry.Path, Icon = ThumbnailIcon(entry.Path) };
            ToolTipService.SetToolTip(item, entry.Path);
            AutomationProperties.SetAutomationId(item, "project.recent" + (i + 1).ToString(CultureInfo.InvariantCulture) + "-menu-item");
            AutomationProperties.SetName(item, title);
            AutomationProperties.SetHelpText(item, entry.Path);
            item.Click += RecentItem_Click;
            RecentFlyout.Items.Add(item);
        }
    }

    private async void RecentItem_Click(object sender, RoutedEventArgs e)
    {
        if (sender is MenuFlyoutItem { Tag: string path })
            await ProjectCommands.OpenRecentAsync(path);
    }

    // The thumbnail of a recent project as a 24 px icon; the folder glyph when the project has none.
    private static IconElement ThumbnailIcon(string projectPath)
    {
        byte[]? png = RecentThumbnails.Read(projectPath);
        if (png == null)
            return new FontIcon { Glyph = "" };
        return new ImageIcon { Source = PngSource.FromPng(png), Width = 24, Height = 24 };
    }

    // The mark: six nails on a circle, each thread joining a nail to the one two places further on (two triangles, a
    // six-point star). Geometry from ui/assets/app-icon/mark.svg, scaled from its 256 px design. The thread takes the accent
    // colour and the nails the text colour, both from the theme. The thread is at least 1 px so it stays visible.
    private void DrawLogo()
    {
        const int nailCount = 6;
        const double design = 256;
        double size = Logo.Width;
        double centre = size / 2;
        double radius = size * 84 / design;
        double nailRadius = size * 13 / design;
        double thickness = Math.Max(1, size * 9 / design);
        Brush thread = (Brush)Application.Current.Resources["AccentFillColorDefaultBrush"];
        Brush nail = (Brush)Application.Current.Resources["TextFillColorPrimaryBrush"];

        Logo.Children.Clear();
        AutomationProperties.SetAccessibilityView(Logo, AccessibilityView.Raw);
        var nails = new Windows.Foundation.Point[nailCount];
        for (int i = 0; i < nailCount; i++)
        {
            double angle = 2 * Math.PI * i / nailCount - Math.PI / 2;
            nails[i] = new Windows.Foundation.Point(centre + radius * Math.Cos(angle), centre + radius * Math.Sin(angle));
        }
        for (int i = 0; i < nailCount; i++)
        {
            Windows.Foundation.Point from = nails[i];
            Windows.Foundation.Point to = nails[(i + 2) % nailCount];
            Logo.Children.Add(new Microsoft.UI.Xaml.Shapes.Line
            {
                X1 = from.X, Y1 = from.Y, X2 = to.X, Y2 = to.Y,
                Stroke = thread, StrokeThickness = thickness,
            });
        }
        foreach (Windows.Foundation.Point at in nails)
        {
            var dot = new Microsoft.UI.Xaml.Shapes.Ellipse { Width = nailRadius * 2, Height = nailRadius * 2, Fill = nail };
            Canvas.SetLeft(dot, at.X - nailRadius);
            Canvas.SetTop(dot, at.Y - nailRadius);
            Logo.Children.Add(dot);
        }
    }

    // The controls the pointer must reach in the bar: the rest of the bar drags the window.
    private void SetPassthroughRegions()
    {
        if (_window == null || XamlRoot == null || !IsLoaded)
            return;
        double scale = XamlRoot.RasterizationScale;
        var rects = new List<Windows.Graphics.RectInt32>();
        foreach (FrameworkElement control in new FrameworkElement[]
                 { NewButton, OpenButton, OpenRecentButton, SaveButton, SaveAsButton, TitleBox, ReadOnlyButton, ReportButton })
        {
            if (!control.IsLoaded || control.ActualWidth <= 0)
                continue;
            Windows.Foundation.Rect bounds = control.TransformToVisual(null)
                .TransformBounds(new Windows.Foundation.Rect(0, 0, control.ActualWidth, control.ActualHeight));
            rects.Add(new Windows.Graphics.RectInt32((int)(bounds.X * scale), (int)(bounds.Y * scale),
                                                     (int)Math.Ceiling(bounds.Width * scale), (int)Math.Ceiling(bounds.Height * scale)));
        }
        InputNonClientPointerSource.GetForWindowId(_window.Id).SetRegionRects(NonClientRegionKind.Passthrough, rects.ToArray());
    }
}
