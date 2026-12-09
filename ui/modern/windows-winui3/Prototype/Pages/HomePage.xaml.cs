// The Home page: the page of a window with no project. Start (New, Open), the recent projects as a list with their filter, and
// the Learn links. The page stays in the navigation once a project is open, and on screen after Open (ShellWindow). New shows
// the Supports page instead. The title bar then holds New, Open, Save and the title. Source: docs/requirements-specification.md
// (section 2.3 lists the stubs).
using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Linq;
using Loomora.WinUI.Session;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Input;
using Microsoft.UI.Xaml.Media;

namespace Loomora.WinUI.Prototype.Pages;

// A recent project as the list shows it: its entry, its place in the list shown (Index, 1 for the first row), the thumbnail
// of its first image (null: the placeholder icon stays) and when it was opened. The row shows the file name without its
// extension, and the full path is its tooltip. ToString is that name, which is what assistive technology reads for the row.
internal sealed class RecentRow
{
    private readonly byte[]? _png;
    private ImageSource? _thumbnail;

    internal RecentRow(RecentEntry entry, int index)
    {
        Entry = entry;
        Index = index;
        _png = RecentThumbnails.Read(entry.Path);
    }

    public RecentEntry Entry { get; }

    // The place of the row in the list shown, from 1. It names the row's cross button (project.recent<N>-remove-button).
    public int Index { get; }

    public string Path => Entry.Path;

    public string Title => System.IO.Path.GetFileNameWithoutExtension(Entry.Path);

    // "Opened 3 days ago": empty when the time of the entry cannot be read.
    public string OpenedText => RelativeTime.OpenedText(Entry.OpenedAt, DateTime.UtcNow);

    public string RemoveId => "project.recent" + Index.ToString(CultureInfo.InvariantCulture) + "-remove-button";

    // The accessible name of the row's cross button.
    public string RemoveName => "Remove " + Title + " from the recent list";

    // Whether the pointer is over the row (set by the page): its cross button is then shown.
    public bool PointerOver { get; set; }

    public ImageSource? Thumbnail => _png == null ? null : _thumbnail ??= PngSource.FromPng(_png);

    public override string ToString() => Title;
}

public sealed partial class HomePage : Page
{
    private static ProjectSession Session => ProjectState.Session;

    // The page is at least this wide (px) for the Learn links to sit beside the recent projects; narrower, they go under them.
    private const double LearnBesideRecentMinWidth = 720;

    // The gap (px) between the recent projects and the Learn links when they sit side by side.
    private const double LearnBesideGap = 64;

    public HomePage()
    {
        InitializeComponent();
        Unavailable.Apply(QuickTourLink, "home.quick-tour");
        Unavailable.Apply(LongTourLink, "home.long-tour");
        RefreshRecents();
        // The page is cached by its frame: it listens to the list only while it is shown.
        Loaded += (sender, e) =>
        {
            Session.RecentProjects.Changed -= RecentProjects_Changed;
            Session.RecentProjects.Changed += RecentProjects_Changed;
            ApplyLayout(ActualWidth);
            RefreshRecents();
        };
        Unloaded += (sender, e) => Session.RecentProjects.Changed -= RecentProjects_Changed;
        SizeChanged += (sender, e) => ApplyLayout(e.NewSize.Width);
        Notice.WireAll(this);
    }

    // Places the recent projects in the wide first column and the Learn links in a narrow right column, or both under each
    // other when the page is narrow (the grid of HomePage.xaml). The controls do not change.
    private void ApplyLayout(double width)
    {
        bool beside = width >= LearnBesideRecentMinWidth;
        ContentGrid.ColumnSpacing = beside ? LearnBesideGap : 0;
        Grid.SetColumn(RecentPanel, 0);
        Grid.SetColumnSpan(RecentPanel, beside ? 1 : 2);
        Grid.SetRow(LearnPanel, beside ? 0 : 1);
        Grid.SetColumn(LearnPanel, beside ? 1 : 0);
    }

    // A project made from this page opens on the Supports page, the first page of the inputs, and its title box takes the
    // focus with the name selected, so the person names the project. A cancelled New stays here.
    private async void NewProject_Click(object sender, RoutedEventArgs e)
    {
        if (!await ProjectCommands.NewAsync())
            return;
        ShellWindow.Current?.ShowSection("supports");
        ShellWindow.Current?.FocusProjectTitle();
    }

    private async void OpenProject_Click(object sender, RoutedEventArgs e) => await ProjectCommands.OpenAsync();

    private async void Tips_Click(object sender, RoutedEventArgs e) => await TipsDialog.ShowAsync(XamlRoot);

    // ---- the recent projects ----

    private void RecentProjects_Changed(object? sender, EventArgs e) => RefreshRecents();

    private void RecentFilter_TextChanged(object sender, TextChangedEventArgs e) => RefreshRecents();

    // One row per recent project whose file exists (Session/Recents.cs) and whose title holds the filter, the most recent first.
    // A project whose file is missing keeps its entry in the list and gets its row back once the file exists again. The list
    // is a GridView with SelectionMode None and ItemClick: no row is ever selected, so a click is the one action on a row, and
    // ItemClick is the event that carries the clicked entry. A new list is set at each change, so the view shows it.
    private void RefreshRecents()
    {
        string filter = RecentFilterBox.Text.Trim();
        List<RecentEntry> present = Session.RecentProjects.Entries.Where(entry => File.Exists(entry.Path)).ToList();
        RecentList.ItemsSource = present
            .Where(entry => filter.Length == 0 ||
                            Path.GetFileNameWithoutExtension(entry.Path).Contains(filter, StringComparison.OrdinalIgnoreCase))
            .Select((entry, index) => new RecentRow(entry, index + 1))
            .ToList();
        int shown = (RecentList.ItemsSource as List<RecentRow>)?.Count ?? 0;
        NoRecentText.Text = shown > 0 ? string.Empty
            : present.Count == 0 ? "No recent project yet. Create one or open a file."
            : "No recent project matches “" + filter + "”.";
        NoRecentText.Visibility = shown > 0 ? Visibility.Collapsed : Visibility.Visible;
    }

    // A click opens the project through the Open command (the unsaved prompt first). A file that has gone since the list
    // was built is reported by the Open command.
    private async void RecentList_ItemClick(object sender, ItemClickEventArgs e)
    {
        if (e.ClickedItem is RecentRow { Entry: RecentEntry entry })
            await ProjectCommands.OpenRecentAsync(entry.Path);
    }

    // The cross button of a row is shown while the pointer is over the row or the button has the keyboard focus. It is hidden
    // with Opacity, not Collapsed, so the keyboard still reaches it. The button is found by its name in the row's template.
    private void RecentRow_PointerEntered(object sender, PointerRoutedEventArgs e)
    {
        if (sender is FrameworkElement { DataContext: RecentRow row } && RemoveButtonOf(sender) is Button button)
        {
            row.PointerOver = true;
            button.Opacity = 1;
        }
    }

    private void RecentRow_PointerExited(object sender, PointerRoutedEventArgs e)
    {
        if (sender is FrameworkElement { DataContext: RecentRow row } && RemoveButtonOf(sender) is Button button)
        {
            row.PointerOver = false;
            button.Opacity = button.FocusState == FocusState.Unfocused ? 0 : 1;
        }
    }

    private void RecentRemove_GotFocus(object sender, RoutedEventArgs e)
    {
        if (sender is Button button)
            button.Opacity = 1;
    }

    private void RecentRemove_LostFocus(object sender, RoutedEventArgs e)
    {
        if (sender is Button { DataContext: RecentRow { PointerOver: false } } button)
            button.Opacity = 0;
    }

    private static Button? RemoveButtonOf(object row) => (row as FrameworkElement)?.FindName("RemoveButton") as Button;

    // Removes a recent project from the list and writes the list (settings.json, never the project file).
    private void RecentRemove_Click(object sender, RoutedEventArgs e)
    {
        if (sender is not FrameworkElement { DataContext: RecentRow row })
            return;
        Session.RecentProjects.Remove(row.Path);
        try
        {
            Session.RecentProjects.Save();
        }
        catch (Exception failure) when (failure is IOException || failure is UnauthorizedAccessException)
        {
            Notice.Error("Removal of \"" + Path.GetFileName(row.Path) + "\" from the recent list",
                         "The recent list could not be written to the data folder.",
                         "The project file was not changed.",
                         "Check that the data folder can be written. The list is written again with the next change.");
        }
    }
}
