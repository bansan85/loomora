using Microsoft.UI.Xaml.Controls;

namespace Loomora.WinUI.Prototype.Pages;

public sealed partial class StringsPage : Page
{
    public StringsPage()
    {
        InitializeComponent();
        Notice.WireAll(this);
        SpoolList.ItemsSource = SampleData.SpoolRows;
    }
}
