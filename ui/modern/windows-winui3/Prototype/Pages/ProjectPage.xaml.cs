using System;
using System.Collections.Generic;
using System.Threading.Tasks;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;

namespace Loomora.WinUI.Prototype.Pages;

public sealed partial class ProjectPage : Page
{
    public ProjectPage()
    {
        InitializeComponent();
        RecentList.ItemsSource = SampleData.RecentProjects;
        TitleBox.Text = ProjectState.Title;
        ProjectState.Changed += ProjectState_Changed;
        RefreshProjectState();
        Notice.WireAll(this);
    }

    private void ProjectState_Changed(object? sender, EventArgs e)
    {
        RefreshProjectState();
    }

    // Shows the title and the counts in the summary, and the unsaved changes notice while the project is dirty.
    private void RefreshProjectState()
    {
        SummaryText.Text = "Project \"" + ProjectState.Title + "\" holds " + Count(SampleData.Images.Count, "image") + ", "
            + Count(SampleData.SupportRows.Count, "support") + ", " + Count(SampleData.LayoutRows.Count, "nail layout")
            + ", " + Count(SampleData.Spools.Count, "spool") + " and " + Count(SampleData.PathRows.Count, "result") + ".";
        UnsavedBar.IsOpen = ProjectState.IsDirty;
    }

    private void TitleBox_TextChanged(object sender, TextChangedEventArgs e)
    {
        if (TitleBox.Text == ProjectState.Title)
            return;
        ProjectState.Title = TitleBox.Text;
        ProjectState.MarkDirty();
    }

    private static string Count(int number, string noun)
    {
        return number + " " + noun + (number == 1 ? "" : "s");
    }

    // Asks about the unsaved changes before leaving the project; the user's choice clears them, Cancel keeps them.
    private async Task<bool> ConfirmLeaveAsync()
    {
        if (!await ProjectState.ConfirmDiscardAsync(XamlRoot))
            return false;
        ProjectState.MarkClean();
        return true;
    }

    private async void NewProject_Click(object sender, RoutedEventArgs e)
    {
        if (await ConfirmLeaveAsync())
            ShellWindow.Current?.Notify("\"New project\". " + Notice.Disclaimer);
    }

    private async void OpenProject_Click(object sender, RoutedEventArgs e)
    {
        if (!await ConfirmLeaveAsync())
            return;
        ShowValidationReport(ProjectValidation.Sample());
        ShellWindow.Current?.Notify("\"Open project\". " + Notice.Disclaimer);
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

    private async void RecentList_ItemClick(object sender, ItemClickEventArgs e)
    {
        string name = e.ClickedItem as string ?? "";
        if (await ConfirmLeaveAsync())
            ShellWindow.Current?.Notify("\"Open " + name + "\". " + Notice.Disclaimer);
    }

    // Prototype: nothing is written, the project only stops being dirty.
    private void Save_Click(object sender, RoutedEventArgs e)
    {
        ProjectState.MarkClean();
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
