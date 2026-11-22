using System;
using System.Collections.Generic;
using System.Threading.Tasks;
using Loomora.WinUI.Session;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Automation;
using Microsoft.UI.Xaml.Controls;

namespace Loomora.WinUI.Prototype.Pages;

public sealed partial class ProjectPage : Page
{
    private const string SaveAsHelp = "Saves a copy of the project with the profile and results set in the options below.";
    private const string SaveHelp = "Writes the changes to the project file; asks for a file name the first time.";

    // The title typed in the box reaches the session one change at a time: the latest text waits while one
    // is being applied (the first edit of an opened project creates its editor on a worker thread).
    private bool _syncing;
    private bool _titleWorking;
    private string? _pendingTitle;

    private static ProjectSession Session => ProjectState.Session;

    public ProjectPage()
    {
        InitializeComponent();
        RecentList.ItemsSource = SampleData.RecentProjects;
        ProjectState.Changed += ProjectState_Changed;
        RefreshProjectState();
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
        TitleBox.IsEnabled = !Session.IsReadOnly;
        AutomationProperties.SetHelpText(TitleBox, Session.ReadOnlyReason ?? string.Empty);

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

    private void ShowValidationReport(ProjectValidation.ValidationReport report)
    {
        FillList(ErrorsList, ErrorsNone, report.Errors);
        FillList(WarningsList, WarningsNone, report.Warnings);
        FillList(NotesList, NotesNone, report.Notes);
        ReportPanel.Visibility = Visibility.Visible;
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
