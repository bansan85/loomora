using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Linq;
using Loomora.WinUI.Session;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Automation;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Input;
using Microsoft.UI.Xaml.Media;

namespace Loomora.WinUI.Prototype.Pages;

// A recent project as the list shows it: its entry, its place in the list shown (Index, 1 for the first row) and the thumbnail
// of its first image (null: the placeholder icon stays). The row shows the file name without its extension; the full path is
// its tooltip. ToString is that name, which is what assistive technology reads for the row.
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

    public string RemoveId => "project.recent" + Index.ToString(CultureInfo.InvariantCulture) + "-remove-button";

    // The accessible name of the row's cross button.
    public string RemoveName => "Remove " + Title + " from the recent list";

    // Whether the pointer is over the row (set by the page): its cross button is then shown.
    public bool PointerOver { get; set; }

    public ImageSource? Thumbnail => _png == null ? null : _thumbnail ??= PngSource.FromPng(_png);

    public override string ToString() => Title;
}

public sealed partial class ProjectPage : Page
{
    private const string SaveAsHelp = "Saves the project to a file of your choice, which becomes its file.";
    private const string SaveHelp = "Writes the changes to the project file; asks for a file name the first time.";

    // The title typed in the box reaches the session one change at a time: the latest text waits while one
    // is being applied (the first edit of an opened project creates its editor on a worker thread).
    private bool _syncing;
    private bool _titleWorking;
    private string? _pendingTitle;

    private static ProjectSession Session => ProjectState.Session;

    // The report the page shows: a report that replaced it while the page was hidden is shown when the page is shown again.
    private SessionReport? _shownReport;

    public ProjectPage()
    {
        InitializeComponent();
        RefreshRecents();
        // The page is cached by its frame: it listens to the events only while it is shown.
        Loaded += (sender, e) =>
        {
            ProjectState.Changed -= ProjectState_Changed;
            ProjectState.Changed += ProjectState_Changed;
            Session.RecentProjects.Changed -= RecentProjects_Changed;
            Session.RecentProjects.Changed += RecentProjects_Changed;
            Session.ReportChanged -= Session_ReportChanged;
            Session.ReportChanged += Session_ReportChanged;
            RefreshProjectState();
            RefreshRecents();
            // The listener was removed while the page was hidden, so a new report is shown here; a closed one stays closed.
            if (!ReferenceEquals(Session.LastReport, _shownReport))
                ShowReport();
        };
        Unloaded += (sender, e) =>
        {
            ProjectState.Changed -= ProjectState_Changed;
            Session.RecentProjects.Changed -= RecentProjects_Changed;
            Session.ReportChanged -= Session_ReportChanged;
        };
        RefreshProjectState();
        ShowReport();
        Notice.WireAll(this);
    }

    private void ProjectState_Changed(object? sender, EventArgs e)
    {
        RefreshProjectState();
    }

    // Shows the title and the state of the controls: the title and Save are disabled for a light (read-only) project, and
    // Save also when there is nothing to save, each with the reason as help text. Save is shown only for a project that has
    // a file: Save as gives a new project its file.
    private void RefreshProjectState()
    {
        if (!_titleWorking)
            ShowTitle(Session.HasProject ? Session.Title : ProjectCommands.NewProjectTitle);
        // Editing controls honour the read-only state through Session/ReadOnly.cs (disabled, reason as help).
        string? readOnlyReason = ReadOnly.Apply(TitleBox, Session);
        ReadOnlyBar.IsOpen = readOnlyReason != null;
        ReadOnlyBar.Message = readOnlyReason == null ? string.Empty : readOnlyReason +
            " You can look at it and use it, but not change it. Use Export to make a copy.";

        // The recent projects are the way in while no project is open: once one is opened or created, the list goes,
        // and the Current project section comes.
        RecentSection.Visibility = Session.HasProject ? Visibility.Collapsed : Visibility.Visible;
        CurrentSection.Visibility = Session.HasProject ? Visibility.Visible : Visibility.Collapsed;

        SaveButton.Visibility = VisibilityOf(Session.Path != null);
        string? saveReason = ProjectCommands.SaveDisabledReason();
        SaveButton.IsEnabled = saveReason == null;
        AutomationProperties.SetHelpText(SaveButton, saveReason ?? SaveHelp);
        string? saveAsReason = ProjectCommands.SaveAsDisabledReason();
        SaveAsButton.IsEnabled = saveAsReason == null;
        AutomationProperties.SetHelpText(SaveAsButton, saveAsReason ?? SaveAsHelp);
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

    // A change of the box is a change of the project title (loomora_editor_set_title through the session, which
    // sets the dirty flag only when the call works). With no project yet, the first change makes a new one. A
    // refused change shows its message and the box goes back to the title the project still has.
    private async void TitleBox_TextChanged(object sender, TextChangedEventArgs e)
    {
        if (_syncing)
            return;
        string text = TitleBox.Text;
        if (!Session.HasProject)
        {
            if (text == ProjectCommands.NewProjectTitle)
                return;
            SessionResult created = Session.New(text);
            if (!created.Succeeded)
            {
                TitleFailed(created);
                RefreshProjectState();
            }
            return;
        }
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
                    TitleFailed(result);
                }
            }
        }
        finally
        {
            _titleWorking = false;
            RefreshProjectState();
        }
    }

    private static void TitleFailed(SessionResult result)
    {
        Notice.Error("Change of the project title", result.Reason, result.Unchanged,
                     "Change the title again when the project is ready.");
    }

    private static Visibility VisibilityOf(bool shown) => shown ? Visibility.Visible : Visibility.Collapsed;

    private async void NewProject_Click(object sender, RoutedEventArgs e)
    {
        await ProjectCommands.NewAsync();
    }

    private async void OpenProject_Click(object sender, RoutedEventArgs e)
    {
        await ProjectCommands.OpenAsync();
    }

    private async void Save_Click(object sender, RoutedEventArgs e)
    {
        await ProjectCommands.SaveAsync();
    }

    private async void SaveAs_Click(object sender, RoutedEventArgs e)
    {
        await ProjectCommands.SaveAsAsync();
    }

    // ---- the report of the last Open ----

    private void Session_ReportChanged(object? sender, EventArgs e) => ShowReport();

    // Fills the report area from the session report. The panel is shown only when the report has an error or a warning, or
    // the project is light (its note says so); a clean full file shows none. A failed open is always shown: its error is the
    // reason when the backend lists no error. The summary line is shown for a failed open only.
    private void ShowReport()
    {
        SessionReport? report = Session.LastReport;
        _shownReport = report;
        if (report == null)
        {
            ReportPanel.Visibility = Visibility.Collapsed;
            return;
        }
        ReportTitle.Text = "Validation report";
        List<string> errors = report.Issues.Where(issue => issue.IsError).Select(IssueText).ToList();
        if (!report.Succeeded && errors.Count == 0 && report.Reason.Length > 0)
            errors.Add(report.Reason);
        List<string> warnings = report.Issues.Where(issue => !issue.IsError).Select(IssueText).ToList();
        ReportSource.Text = report.Succeeded ? string.Empty : FailureText(report);
        ReportSource.Visibility = VisibilityOf(!report.Succeeded);
        FillSection(ErrorsHeading, ErrorsList, errors);
        FillSection(WarningsHeading, WarningsList, warnings);
        FillSection(NotesHeading, NotesList, report.Notes.ToList());
        bool shown = !report.Succeeded || errors.Count > 0 || warnings.Count > 0 || Session.IsLight;
        ReportPanel.Visibility = VisibilityOf(shown);
        if (shown)
            ReportPanel.StartBringIntoView();
    }

    // One report line of an issue: its code, then its message, then the entry it is about.
    internal static string IssueText(SessionIssue issue)
    {
        // The code first: it is what a person quotes, and what the tests read ("entry.sha256: ...").
        string message = issue.Message.Trim();
        string text = issue.Code.Length == 0 ? message : message.Length == 0 ? issue.Code : issue.Code + ": " + message;
        return issue.Entry.Length > 0 ? text + " (" + issue.Entry + ")" : text;
    }

    // The sentence of a failed Open: the file, the reason, and that the current project is unchanged.
    private static string FailureText(SessionReport report)
    {
        string name = "\"" + Path.GetFileName(report.Path) + "\"";
        return "Open of " + name + " failed: " + Sentence(report.Reason) + " The current project is unchanged.";
    }

    private static string Sentence(string text)
    {
        string trimmed = text.Trim();
        return trimmed.Length == 0 || trimmed[trimmed.Length - 1] == '.' ? trimmed : trimmed + ".";
    }

    // Fills one section of the report: its heading and its list are shown only when there is an item.
    private static void FillSection(TextBlock heading, ItemsControl list, IReadOnlyList<string> items)
    {
        list.ItemsSource = items;
        Visibility visibility = VisibilityOf(items.Count > 0);
        heading.Visibility = visibility;
        list.Visibility = visibility;
    }

    private void CloseReport_Click(object sender, RoutedEventArgs e)
    {
        ReportPanel.Visibility = Visibility.Collapsed;
    }

    // ---- the recent projects ----

    private void RecentProjects_Changed(object? sender, EventArgs e) => RefreshRecents();

    // One row per recent project whose file exists (Session/Recents.cs), the most recent first. A project whose file is missing
    // keeps its entry in the list and gets its row back once the file exists again. The list is a ListView with SelectionMode
    // None and ItemClick: no row is ever selected, so a click is the one action on a row, and ItemClick is the event that
    // carries the clicked entry (SelectionChanged would need a selection). A new list is set at each change, so the ListView
    // shows it.
    private void RefreshRecents()
    {
        RecentList.ItemsSource = Session.RecentProjects.Entries
            .Where(entry => File.Exists(entry.Path))
            .Select((entry, index) => new RecentRow(entry, index + 1))
            .ToList();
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
