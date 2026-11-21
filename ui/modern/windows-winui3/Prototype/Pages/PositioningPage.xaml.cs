using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;

namespace Loomora.WinUI.Prototype.Pages;

public sealed partial class PositioningPage : Page
{
    public PositioningPage()
    {
        InitializeComponent();
        Notice.WireAll(this);
        PrinterBox.ItemsSource = SampleData.Printers;
    }

    // The session has its own window, which shows its own notices.
    private void StartSession_Click(object sender, RoutedEventArgs e)
    {
        new ArSessionWindow().Activate();
    }
}
