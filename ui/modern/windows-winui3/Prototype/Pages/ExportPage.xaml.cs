using Microsoft.UI.Xaml.Controls;

namespace Loomora.WinUI.Prototype.Pages;

public sealed partial class ExportPage : Page
{
    public ExportPage()
    {
        InitializeComponent();
        PrinterBox.ItemsSource = SampleData.Printers;
        Notice.WireAll(this);
    }
}
