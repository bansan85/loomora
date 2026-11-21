using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;

namespace Loomora.WinUI.Prototype.Pages;

public sealed partial class NetworkPage : Page
{
    // Index of "A remote server": the only choice that takes an address and a connection.
    private const int RemoteServerIndex = 1;

    public NetworkPage()
    {
        InitializeComponent();
        Notice.WireAll(this);
        LocationRadios.SelectionChanged += (sender, e) => UpdateLocation();
        UpdateLocation();
    }

    private void UpdateLocation()
    {
        RemotePanel.Visibility = LocationRadios.SelectedIndex == RemoteServerIndex
            ? Visibility.Visible
            : Visibility.Collapsed;
    }
}
