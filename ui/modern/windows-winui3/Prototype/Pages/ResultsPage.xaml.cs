using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;

namespace Loomora.WinUI.Prototype.Pages;

public sealed partial class ResultsPage : Page
{
    public ResultsPage()
    {
        InitializeComponent();
        ResultRowText.Text = SampleData.ResultRow;
        Notice.WireAll(this);
    }

    // Opens the player window on the same project (contract: Results, "Open in workshop").
    private void OnOpenInWorkshopClick(object sender, RoutedEventArgs e)
    {
        if (ShellWindow.Current is { } owner)
            new PlayerWindow(owner).Activate();
    }

    // Opens the AR placement session (contract: Results, "Place with AR").
    private void OnPlaceWithArClick(object sender, RoutedEventArgs e)
    {
        new ArSessionWindow().Activate();
    }
}
