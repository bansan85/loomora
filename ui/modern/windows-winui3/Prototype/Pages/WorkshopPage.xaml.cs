using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;

namespace Loomora.WinUI.Prototype.Pages;

public sealed partial class WorkshopPage : Page
{
    public WorkshopPage()
    {
        InitializeComponent();
        Notice.WireAll(this);
    }

    // Opens the player window on the same project (contract: Workshop, "Open workshop window").
    private void OnOpenWorkshopWindowClick(object sender, RoutedEventArgs e)
    {
        if (ShellWindow.Current is { } owner)
            new PlayerWindow(owner).Activate();
    }
}
