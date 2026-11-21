using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;

namespace Loomora.WinUI.Prototype.Pages;

public sealed partial class PathExportPage : Page
{
    public PathExportPage()
    {
        InitializeComponent();
        Notice.WireAll(this);
        PathBox.ItemsSource = SampleData.PathRows;
        PathBox.DisplayMemberPath = nameof(PathRow.Name);
        PathBox.SelectedIndex = 0;
    }
}
