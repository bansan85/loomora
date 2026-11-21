using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;

namespace Loomora.WinUI.Prototype.Pages;

public sealed partial class PathExportPage : Page
{
    // Index of "Weaving G-code" in the machine files: the only file that takes a feed rate.
    private const int WeavingGCodeIndex = 0;

    public PathExportPage()
    {
        InitializeComponent();
        Notice.WireAll(this);
        PathBox.ItemsSource = SampleData.PathRows;
        PathBox.DisplayMemberPath = nameof(PathRow.Name);
        PathBox.SelectedIndex = 0;
        MachineFileRadios.SelectionChanged += (sender, e) => UpdateFeedRate();
        UpdateFeedRate();
    }

    private void UpdateFeedRate()
    {
        FeedRateBox.Visibility = MachineFileRadios.SelectedIndex == WeavingGCodeIndex
            ? Visibility.Visible
            : Visibility.Collapsed;
    }
}
