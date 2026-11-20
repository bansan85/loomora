using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;

namespace Loomora.WinUI.Prototype.Pages;

public sealed partial class ProjectPage : Page
{
    // Content width from which the page shows two columns; below it, one column in reading order.
    private const double TwoColumnsMinWidth = 840;

    public ProjectPage()
    {
        InitializeComponent();
        RecentList.ItemsSource = SampleData.RecentProjects;
        SummaryText.Text = "This project holds " + Count(SampleData.Frames, "frame") + ", "
            + Count(SampleData.Layouts, "nail layout") + ", " + Count(SampleData.Images, "image") + ", "
            + Count(SampleData.Spools, "spool") + " and " + Count(SampleData.Results, "result") + ".";
        Notice.WireAll(this);
        SizeChanged += (sender, e) => ApplyLayout(e.NewSize.Width);
    }

    private static string Count(int number, string noun)
    {
        return number + " " + noun + (number == 1 ? "" : "s");
    }

    private void ApplyLayout(double width)
    {
        bool twoColumns = width >= TwoColumnsMinWidth;
        Columns.ColumnSpacing = twoColumns ? 48 : 0;
        Columns.RowSpacing = twoColumns ? 0 : 32;
        RightColumn.Width = twoColumns ? new GridLength(1, GridUnitType.Star) : new GridLength(0);
        Grid.SetColumn(RightPanel, twoColumns ? 1 : 0);
        Grid.SetRow(RightPanel, twoColumns ? 0 : 1);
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
