using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;

namespace Loomora.WinUI.Prototype.Pages;

public sealed partial class ProjectPage : Page
{
    public ProjectPage()
    {
        InitializeComponent();
        RecentList.ItemsSource = SampleData.RecentProjects;
        SummaryText.Text = "This project holds " + Count(SampleData.ImageRows.Count, "image") + ", "
            + Count(SampleData.SupportRows.Count, "support") + ", " + Count(SampleData.LayoutRows.Count, "nail layout")
            + ", " + Count(SampleData.Spools.Count, "spool") + " and " + Count(SampleData.Results, "result") + ".";
        Notice.WireAll(this);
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

    private void OpenExport_Click(object sender, RoutedEventArgs e)
    {
        ShellWindow.Current?.ShowSection("export");
    }

    private void OpenTransfer_Click(object sender, RoutedEventArgs e)
    {
        ShellWindow.Current?.ShowSection("transfer");
    }
}
