using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Threading.Tasks;
using Loomora.WinUI.Services;
using Loomora.WinUI.Session;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Automation;
using Microsoft.UI.Xaml.Controls;

namespace Loomora.WinUI.Prototype.Pages;

public sealed partial class ProjectPage : Page
{
    private const string SaveAsHelp = "Saves the project to a file of your choice, which becomes its file.";
    private const string ExportHelp = "Writes a copy of the saved project to a file of your choice, with the options above.";
    private const string FullDisabledHelp = "A light project has no sources or processing data, so it can only be " +
                                            "exported with the light profile.";
    private const string ValidateHelp = "Checks a project file and shows its report without opening it.";
    private const string SaveHelp = "Writes the changes to the project file; asks for a file name the first time.";

    // The title typed in the box reaches the session one change at a time: the latest text waits while one
    // is being applied (the first edit of an opened project creates its editor on a worker thread).
    private bool _syncing;
    private bool _titleWorking;
    private string? _pendingTitle;

    private bool _validating;

    // Export options: the profile the person chose (a light project always exports as light), whether only the
    // checked results are exported, and the rows of the result list with the results the person checked.
    private ExportProfile _profile = ExportProfile.Full;
    private bool _selectedOnly;
    private bool _exportSync;
    private readonly HashSet<uint> _checkedResults = new HashSet<uint>();
    private List<uint> _rowIds = new List<uint>();
    private string? _rowsKey;
    private string? _rowsProject;

    private static ProjectSession Session => ProjectState.Session;

    // The recent project whose file was not found when it was clicked: the notice offers to remove it from the list.
    private string? _missingRecent;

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
            ResultRowSource.MenuClosed -= ResultMenu_Closed;
            ResultRowSource.MenuClosed += ResultMenu_Closed;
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
            ResultRowSource.MenuClosed -= ResultMenu_Closed;
        };
        RefreshProjectState();
        ShowReport();
        Notice.WireAll(this);
    }

    private void ProjectState_Changed(object? sender, EventArgs e)
    {
        RefreshProjectState();
    }

    // The number of items of a kind in the open project; 0 when there is none.
    private int ItemCount(int kind) => Session.HasProject ? Session.Items(kind).Count : 0;

    // Shows the title and the counts in the summary, the unsaved changes notice while the project is dirty,
    // and the state of the controls: the title and Save are disabled for a light (read-only) project, and
    // Save also when there is nothing to save, each with the reason as help text.
    private void RefreshProjectState()
    {
        SummaryText.Text = "Project \"" + ProjectState.Title + "\" holds " + Count(ItemCount(Native.KindImage), "image") + ", "
            + Count(ItemCount(Native.KindFrame), "support") + ", " + Count(ItemCount(Native.KindLayout), "nail layout")
            + ", " + Count(ItemCount(Native.KindSpool), "spool") + " and "
            + Count(ItemCount(Native.KindResult), "result") + ".";
        UnsavedBar.IsOpen = ProjectState.IsDirty;
        if (Session.IsDirty)
            SavedBar.IsOpen = false;

        if (!_titleWorking)
            ShowTitle(Session.HasProject ? Session.Title : ProjectCommands.NewProjectTitle);
        // Editing controls honour the read-only state through Session/ReadOnly.cs (disabled, reason as help).
        string? readOnlyReason = ReadOnly.Apply(TitleBox, Session);
        ReadOnlyBar.IsOpen = readOnlyReason != null;
        ReadOnlyBar.Message = readOnlyReason == null ? string.Empty : readOnlyReason +
            " You can look at it and use it, but not change it. Use Export to make a copy.";

        // Validate a file touches no project, but waits for the running operation (one dialog at a time).
        bool validateFree = !Session.IsBusy && !_validating;
        ValidateButton.IsEnabled = validateFree;
        AutomationProperties.SetHelpText(ValidateButton, validateFree ? ValidateHelp : "Another operation is in progress.");

        string? saveReason = ProjectCommands.SaveDisabledReason();
        SaveButton.IsEnabled = saveReason == null;
        AutomationProperties.SetHelpText(SaveButton, saveReason ?? SaveHelp);
        string? saveAsReason = ProjectCommands.SaveAsDisabledReason();
        SaveAsButton.IsEnabled = saveAsReason == null;
        AutomationProperties.SetHelpText(SaveAsButton, saveAsReason ?? SaveAsHelp);

        RefreshExport();
    }

    // The export options follow the open project: a light project cannot be exported as full (the radio is
    // disabled with the reason), the result list is the one of the project, and Export is disabled with the
    // reason while the project has no saved file, has unsaved changes or the session is busy.
    private void RefreshExport()
    {
        bool light = Session.IsReadOnly;
        FullRadio.IsEnabled = !light;
        AutomationProperties.SetHelpText(FullRadio, light ? FullDisabledHelp : string.Empty);
        int wanted = light || _profile == ExportProfile.Light ? 1 : 0;
        if (ProfileGroup.SelectedIndex != wanted)
        {
            _exportSync = true;
            try
            {
                ProfileGroup.SelectedIndex = wanted;
            }
            finally
            {
                _exportSync = false;
            }
        }

        RefreshResultRows();

        string? reason = ProjectCommands.ExportDisabledReason();
        ExportButton.IsEnabled = reason == null;
        AutomationProperties.SetHelpText(ExportButton, reason ?? ExportHelp);
        ExportHint.Text = reason ?? string.Empty;

        RefreshResults();
    }

    // The results of the project in a list: thumbnail, name and facts, and the menu that renames or deletes each one
    // (the rows are read-only for a light project and for a result on a 3D frame). Only the latest call is shown.
    // The list is replaced only when what the rows show has changed (the key of ResultRowSource.KeyOf), never while
    // the menu of one of its rows is open, and a load of rows that are already being loaded is not started again.
    private int _resultsGeneration;
    private string? _resultsKey;
    private bool _resultsDeferred;

    private async void RefreshResults()
    {
        if (ResultRowSource.IsMenuOpen)
        {
            _resultsDeferred = true;
            return;
        }
        _resultsDeferred = false;
        IReadOnlyList<ResultRecord> records = ResultItems.Read(Session);
        string key = ResultRowSource.KeyOf(Session, records);
        if (key == _resultsKey)
            return;
        _resultsKey = key;
        int generation = ++_resultsGeneration;
        List<ResultRow> rows = await ResultRowSource.LoadAsync(Session, "project", forWorkshop: false, records);
        if (generation != _resultsGeneration)
            return;
        if (ResultRowSource.IsMenuOpen)
        {
            // A menu opened while the rows were loading: the list stays as it is and is rebuilt once the menu closed.
            _resultsKey = null;
            _resultsDeferred = true;
            return;
        }
        ResultsList.ItemsSource = rows;
    }

    private void ResultMenu_Closed(object? sender, EventArgs e)
    {
        if (_resultsDeferred)
            RefreshResults();
    }

    private void ResultActions_Click(object sender, RoutedEventArgs e)
    {
        if (sender is FrameworkElement { DataContext: ResultRow row } element)
            ResultRowSource.ShowMenu(element, row);
    }

    // One check box per result of the open project, with the id the matrix names it by in its automation id
    // (project.result<N>-check) and the number of lines read through the reader. Rebuilt only when the project
    // or its results change, so a check is kept while the person edits the title.
    private void RefreshResultRows()
    {
        IReadOnlyList<uint> ids = Session.HasProject ? Session.Items(Native.KindResult) : Array.Empty<uint>();
        string project = Session.HasProject ? Session.ProjectId ?? Session.Path ?? string.Empty : string.Empty;
        string key = project + "|" + string.Join(",", ids);
        if (key != _rowsKey)
        {
            _rowsKey = key;
            if (project != _rowsProject)
            {
                _rowsProject = project;
                _checkedResults.Clear();
            }
            _checkedResults.IntersectWith(ids);
            _rowIds = ids.ToList();
            HashSet<uint> on3D = ResultChoices.Of(Session).Where(choice => choice.Is3D).Select(choice => choice.Id).ToHashSet();
            _checkedResults.ExceptWith(on3D);
            ResultRows.Children.Clear();
            foreach (uint id in _rowIds)
                ResultRows.Children.Add(MakeResultRow(id, on3D.Contains(id)));
        }
        ResultRows.Visibility = _selectedOnly && _rowIds.Count > 0 ? Visibility.Visible : Visibility.Collapsed;
        NoResultsText.Visibility = _selectedOnly && _rowIds.Count == 0 ? Visibility.Visible : Visibility.Collapsed;
    }

    // A result on a 3D frame is listed disabled and unchecked, "3D, planned" (FR-013): it is not offered to a subset
    // export. It still goes with All results, unchanged.
    private CheckBox MakeResultRow(uint id, bool is3D)
    {
        string label = "Result " + id;
        long lines = Session.ReaderHandle == 0 ? -1 : Native.ResultStepCount(Session.ReaderHandle, id);
        string content = lines < 0 ? label : label + ": " + Count((int)Math.Min(lines, int.MaxValue), "line");
        var box = new CheckBox { Content = content, IsChecked = _checkedResults.Contains(id) };
        AutomationProperties.SetName(box, "Include " + label);
        if (is3D)
        {
            box.IsEnabled = false;
            box.IsChecked = false;
            AutomationProperties.SetHelpText(box, "3D, planned. " + (Unavailable.Find("support.3d")?.Reason ?? string.Empty));
        }
        AutomationProperties.SetAutomationId(box, "project.result" + id + "-check");
        box.Checked += (sender, e) => _checkedResults.Add(id);
        box.Unchecked += (sender, e) => _checkedResults.Remove(id);
        return box;
    }

    private void FullProfile_Checked(object sender, RoutedEventArgs e)
    {
        if (!_exportSync)
            _profile = ExportProfile.Full;
    }

    private void LightProfile_Checked(object sender, RoutedEventArgs e)
    {
        if (!_exportSync)
            _profile = ExportProfile.Light;
    }

    // Export: the destination picker, then the session export with the profile and the results of the options.
    // Selected results with no result checked goes to the session as an empty list, which it refuses (the message
    // is shown in the notice bar like any other refusal). The warnings of a successful export are listed in the
    // report area.
    private async void Export_Click(object sender, RoutedEventArgs e)
    {
        ExportProfile profile = Session.IsReadOnly ? ExportProfile.Light : _profile;
        IReadOnlyList<uint>? ids = _selectedOnly ? _rowIds.Where(_checkedResults.Contains).ToList() : null;
        ProjectCommands.ExportRun? run = await ProjectCommands.ExportAsync(profile, ids);
        if (run != null && run.Result.Succeeded)
            ShowExportReport(run);
    }

    // The report area after a successful export: where it went and with what, and the backend warnings.
    private void ShowExportReport(ProjectCommands.ExportRun run)
    {
        List<string> warnings = run.Result.Issues.Where(issue => !issue.IsError).Select(IssueText).ToList();
        ReportTitle.Text = "Export report";
        ReportSource.Text = "Export to \"" + Path.GetFileName(run.Path) + "\" with the " +
                            (run.Profile == ExportProfile.Light ? "light" : "full") + " profile and " +
                            Count(run.ResultCount, "result") + ": no error, " + Count(warnings.Count, "warning") + ".";
        FillList(ErrorsList, ErrorsNone, new List<string>());
        FillList(WarningsList, WarningsNone, warnings);
        FillList(NotesList, NotesNone, new List<string>());
        ReportPanel.Visibility = Visibility.Visible;
        ReportPanel.StartBringIntoView();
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

    private static string Count(int number, string noun)
    {
        return number + " " + noun + (number == 1 ? "" : "s");
    }

    private async void NewProject_Click(object sender, RoutedEventArgs e)
    {
        await ProjectCommands.NewAsync();
    }

    private async void OpenProject_Click(object sender, RoutedEventArgs e)
    {
        await ProjectCommands.OpenAsync();
    }

    // ---- Validate a file ----

    // Picks a file and checks it with the backend (loomora_validate_path): the report is shown in the page and
    // announced; the file is not opened and the current project is untouched.
    private async void ValidateFile_Click(object sender, RoutedEventArgs e)
    {
        if (_validating || Session.IsBusy)
            return;
        _validating = true;
        RefreshProjectState();
        try
        {
            nint handle = ShellWindow.Current is ShellWindow shell ? WinRT.Interop.WindowNative.GetWindowHandle(shell) : 0;
            string? path = await Pickers.PickOpenFileAsync(handle, new[] { ".loomora" });
            if (path == null)
                return;
            string name = "\"" + Path.GetFileName(path) + "\"";
            SessionResult result = await Session.ValidateAsync(path);
            if (result.Cancelled)
                ShellWindow.Current?.Notify("Validation of " + name + " cancelled. The file was not changed. " +
                                            "Validate it again when you are ready.");
            else if (result.Code == ProjectSession.ErrRefused)
                Notice.Error("Validation of " + name, result.Reason, result.Unchanged,
                             "Wait for the other operation to finish, then try again.");
            else if (Session.LastReport != null)
                ShellWindow.Current?.Notify(ReportSummary(Session.LastReport));
        }
        finally
        {
            _validating = false;
            RefreshProjectState();
        }
    }

    // ---- the report of the last Open or Validate ----

    private void Session_ReportChanged(object? sender, EventArgs e) => ShowReport();

    // Fills the report area from the session report: errors, warnings and notes, each "None" when empty.
    // A failure with no error line in the backend report shows its reason as the error.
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
        ReportSource.Text = ReportSummary(report);
        FillList(ErrorsList, ErrorsNone, errors);
        FillList(WarningsList, WarningsNone, warnings);
        FillList(NotesList, NotesNone, report.Notes.ToList());
        ReportPanel.Visibility = Visibility.Visible;
        ReportPanel.StartBringIntoView();
    }

    private static string IssueText(SessionIssue issue)
    {
        // The code first: it is what a person quotes, and what the tests read ("entry.sha256: ...").
        string message = issue.Message.Trim();
        string text = issue.Code.Length == 0 ? message : message.Length == 0 ? issue.Code : issue.Code + ": " + message;
        return issue.Entry.Length > 0 ? text + " (" + issue.Entry + ")" : text;
    }

    // One sentence about the file the report is about: what was done and how it ended.
    private static string ReportSummary(SessionReport report)
    {
        string name = "\"" + Path.GetFileName(report.Path) + "\"";
        int errors = report.Issues.Count(issue => issue.IsError);
        int warnings = report.Issues.Count - errors;
        string counts = errors == 0 && !report.Succeeded
            ? "a problem was found"
            : (errors == 0 ? "no error" : Count(errors, "error")) + ", " + Count(warnings, "warning");
        if (report.IsValidation)
            return report.Succeeded
                ? "Validation of " + name + ": " + counts + ". The file was not opened."
                : "Validation of " + name + " found a problem: " + Sentence(report.Reason) +
                  " The file was not opened.";
        return report.Succeeded
            ? "Opened " + name + ": " + counts + "."
            : "Open of " + name + " failed: " + Sentence(report.Reason) + " The current project is unchanged.";
    }

    private static string Sentence(string text)
    {
        string trimmed = text.Trim();
        return trimmed.Length == 0 || trimmed[trimmed.Length - 1] == '.' ? trimmed : trimmed + ".";
    }

    private static void FillList(ItemsControl list, TextBlock none, IReadOnlyList<string> items)
    {
        list.ItemsSource = items;
        none.Visibility = items.Count == 0 ? Visibility.Visible : Visibility.Collapsed;
    }

    private void CloseReport_Click(object sender, RoutedEventArgs e)
    {
        ReportPanel.Visibility = Visibility.Collapsed;
    }

    // ---- the recent projects ----

    private void RecentProjects_Changed(object? sender, EventArgs e) => RefreshRecents();

    // One row per recent project (Session/Recents.cs), the most recent first. The list is a ListView with SelectionMode
    // None and ItemClick: no row is ever selected, so a click is the one action on a row, and ItemClick is the event that
    // carries the clicked entry (SelectionChanged would need a selection). A new list is set at each change, so the
    // ListView shows it.
    private void RefreshRecents()
    {
        List<RecentRow> rows = Session.RecentProjects.Entries.Select(entry => new RecentRow(entry, null)).ToList();
        RecentList.ItemsSource = rows;
        _ = ShowRecentThumbnailsAsync(rows);
    }

    private int _recentTicket;

    // The rows again with the thumbnail kept for each project (RecentThumbnails), read off the UI thread; a newer
    // refresh makes this one stop.
    private async Task ShowRecentThumbnailsAsync(List<RecentRow> rows)
    {
        int ticket = ++_recentTicket;
        var shown = new List<RecentRow>();
        foreach (RecentRow row in rows)
        {
            byte[]? png = await Task.Run(() => RecentThumbnails.Read(row.Entry.Path));
            shown.Add(new RecentRow(row.Entry, await PngSource.DecodeAsync(png)));
        }
        if (ticket == _recentTicket && shown.Any(row => row.Thumbnail != null))
            RecentList.ItemsSource = shown;
    }

    // A click opens the project through the Open command (the unsaved prompt first). A file that is not there is not
    // opened: the notice says so and offers to remove the entry from the list.
    private async void RecentList_ItemClick(object sender, ItemClickEventArgs e)
    {
        if (e.ClickedItem is not RecentRow row)
            return;
        RecentEntry entry = row.Entry;
        if (!File.Exists(entry.Path))
        {
            ShowMissingRecent(entry.Path);
            return;
        }
        HideMissingRecent();
        await ProjectCommands.OpenRecentAsync(entry.Path);
    }

    private void ShowMissingRecent(string path)
    {
        _missingRecent = path;
        MissingRecentBar.Message = "The file was not found: " + path + ". Remove it from the list, or choose another file.";
        MissingRecentBar.IsOpen = true;
    }

    private void HideMissingRecent()
    {
        _missingRecent = null;
        MissingRecentBar.IsOpen = false;
    }

    // Removes the missing project from the recent list and writes the list (settings.json, never the project file).
    private void RemoveRecent_Click(object sender, RoutedEventArgs e)
    {
        string? path = _missingRecent;
        if (path == null)
            return;
        Session.RecentProjects.Remove(path);
        HideMissingRecent();
        try
        {
            Session.RecentProjects.Save();
        }
        catch (Exception failure) when (failure is IOException || failure is UnauthorizedAccessException)
        {
            Notice.Error("Removal of \"" + Path.GetFileName(path) + "\" from the recent list",
                         "The recent list could not be written to the data folder.",
                         "The project file was not changed.",
                         "Check that the data folder can be written. The list is written again with the next change.");
        }
    }

    private async void Save_Click(object sender, RoutedEventArgs e)
    {
        ShowSaved(await ProjectCommands.SaveAsync());
    }

    private async void SaveAs_Click(object sender, RoutedEventArgs e)
    {
        ShowSaved(await ProjectCommands.SaveAsAsync());
    }

    // A successful save also shows in the page; a failure is only in the notice bar of the shell.
    private void ShowSaved(SessionResult? result)
    {
        if (result == null || !result.Succeeded)
            return;
        SavedBar.Message = Notice.SaveText(result, Session.Path);
        SavedBar.IsOpen = true;
    }

    private void AllResults_Checked(object sender, RoutedEventArgs e)
    {
        _selectedOnly = false;
        RefreshResultRows();
    }

    private void SelectedResults_Checked(object sender, RoutedEventArgs e)
    {
        _selectedOnly = true;
        RefreshResultRows();
    }

}

// A recent project as the list shows it: its entry and its thumbnail (null: the row shows an icon). ToString is the
// title, which is what assistive technology reads for the row.
internal sealed class RecentRow
{
    internal RecentRow(RecentEntry entry, Microsoft.UI.Xaml.Media.ImageSource? thumbnail)
    {
        Entry = entry;
        Thumbnail = thumbnail;
    }

    public RecentEntry Entry { get; }

    public string Title => Entry.Title;

    public string Path => Entry.Path;

    public Microsoft.UI.Xaml.Media.ImageSource? Thumbnail { get; }

    public override string ToString() => Title;
}
