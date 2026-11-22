using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Runtime.InteropServices;
using System.Threading.Tasks;
using Loomora.WinUI.Services;
using Loomora.WinUI.Session;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Automation;
using Microsoft.UI.Xaml.Controls;

namespace Loomora.WinUI.Prototype.Pages;

public sealed partial class ProjectPage : Page
{
    private const string SaveAsHelp = "Saves a copy of the project with the profile and results set in the options below.";
    private const string ValidateHelp = "Checks a project file and shows its report without opening it.";
    private const string SaveHelp = "Writes the changes to the project file; asks for a file name the first time.";

    // The title typed in the box reaches the session one change at a time: the latest text waits while one
    // is being applied (the first edit of an opened project creates its editor on a worker thread).
    private bool _syncing;
    private bool _titleWorking;
    private string? _pendingTitle;

    // The progress dialog of the running Open or Validate (shown only when it lasts), and its parts.
    private ContentDialog? _progressDialog;
    private ProgressBar? _progressBar;
    private TextBlock? _progressText;
    private SessionOperation? _progressFor;
    private bool _validating;

    private static ProjectSession Session => ProjectState.Session;

    public ProjectPage()
    {
        InitializeComponent();
        RecentList.ItemsSource = SampleData.RecentProjects;
        ProjectState.Changed += ProjectState_Changed;
        Session.OperationChanged += Session_OperationChanged;
        Session.ReportChanged += Session_ReportChanged;
        RefreshProjectState();
        ShowReport();
        Notice.WireAll(this);
    }

    private void ProjectState_Changed(object? sender, EventArgs e)
    {
        RefreshProjectState();
    }

    // Shows the title and the counts in the summary, the unsaved changes notice while the project is dirty,
    // and the state of the controls: the title and Save are disabled for a light (read-only) project, and
    // Save also when there is nothing to save, each with the reason as help text.
    private void RefreshProjectState()
    {
        SummaryText.Text = "Project \"" + ProjectState.Title + "\" holds " + Count(SampleData.Images.Count, "image") + ", "
            + Count(SampleData.SupportRows.Count, "support") + ", " + Count(SampleData.LayoutRows.Count, "nail layout")
            + ", " + Count(SampleData.Spools.Count, "spool") + " and " + Count(SampleData.PathRows.Count, "result") + ".";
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
        if (report == null)
        {
            ReportPanel.Visibility = Visibility.Collapsed;
            return;
        }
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

    // ---- progress and Cancel of the running Open or Validate ----

    private static readonly TimeSpan ProgressDelay = TimeSpan.FromMilliseconds(400);

    // The dialog appears only when the operation lasts (a small file opens at once, with no flicker), shows
    // the progress when the backend gives a total, and its Cancel stops the operation: the session is left
    // as it was. It closes by itself when the operation ends.
    private void Session_OperationChanged(object? sender, EventArgs e)
    {
        SessionOperation? operation = Session.Operation;
        if (operation == null)
        {
            _progressFor = null;
            _progressDialog?.Hide();
            return;
        }
        if (!ReferenceEquals(_progressFor, operation))
        {
            _progressFor = operation;
            _ = ShowProgressAsync(operation);
            return;
        }
        UpdateProgress(operation);
    }

    private async Task ShowProgressAsync(SessionOperation operation)
    {
        await Task.Delay(ProgressDelay);
        if (!ReferenceEquals(Session.Operation, operation) || _progressDialog != null)
            return;
        XamlRoot? root = (ShellWindow.Current?.Content as FrameworkElement)?.XamlRoot;
        if (root == null)
            return;
        _progressText = new TextBlock { TextWrapping = TextWrapping.Wrap };
        _progressBar = new ProgressBar { IsIndeterminate = true, Minimum = 0, Maximum = 100 };
        AutomationProperties.SetAutomationId(_progressBar, "progress.operation-progress");
        AutomationProperties.SetName(_progressBar, operation.Name + " the file");
        ContentDialog dialog = new ContentDialog
        {
            XamlRoot = root,
            Title = operation.Name + " the file",
            Content = new StackPanel { Spacing = 12, Children = { _progressText, _progressBar } },
            CloseButtonText = "Cancel",
            DefaultButton = ContentDialogButton.Close,
        };
        dialog.Opened += (s, args) => UnsavedPrompt.Name(dialog, "CloseButton", "progress.cancel-button", "Cancel");
        UpdateProgress(operation);
        _progressDialog = dialog;
        try
        {
            await dialog.ShowAsync();
            // Closed with Cancel or Escape while the operation still runs: stop it. When the operation
            // itself ended, the session has no operation any more and nothing is asked.
            if (ReferenceEquals(Session.Operation, operation))
                Session.CancelOperation();
        }
        catch (Exception ex) when (ex is COMException || ex is InvalidOperationException)
        {
            // Another dialog is open: the operation runs without one and ends by itself.
        }
        finally
        {
            _progressDialog = null;
            _progressBar = null;
            _progressText = null;
        }
    }

    private void UpdateProgress(SessionOperation operation)
    {
        if (_progressText == null || _progressBar == null)
            return;
        string name = "\"" + Path.GetFileName(operation.Path) + "\"";
        if (operation.CancelRequested)
        {
            _progressText.Text = "Cancelling. The current project stays as it is.";
            return;
        }
        _progressText.Text = operation.Name + " " + name + "...";
        if (operation.Total > 0)
        {
            _progressBar.IsIndeterminate = false;
            _progressBar.Value = Math.Min(100.0, 100.0 * operation.Done / operation.Total);
            _progressText.Text += " " + ((int)_progressBar.Value).ToString(CultureInfo.InvariantCulture) + "%";
        }
    }

    private void CloseReport_Click(object sender, RoutedEventArgs e)
    {
        ReportPanel.Visibility = Visibility.Collapsed;
    }

    // The recent list is still sample data (no path is kept yet): choosing a project opens nothing.
    private void RecentList_ItemClick(object sender, ItemClickEventArgs e)
    {
        string name = e.ClickedItem as string ?? "";
        ShellWindow.Current?.Notify("\"Open " + name + "\". " + Notice.Disclaimer);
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
        Result1Check.IsEnabled = false;
    }

    private void SelectedResults_Checked(object sender, RoutedEventArgs e)
    {
        Result1Check.IsEnabled = true;
    }

}
