using System;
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

    private void RecentList_ItemClick(object sender, ItemClickEventArgs e)
    {
        string name = e.ClickedItem as string ?? "";
        ShellWindow.Current?.Notify("\"Open " + name + "\". " + Notice.Disclaimer);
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
