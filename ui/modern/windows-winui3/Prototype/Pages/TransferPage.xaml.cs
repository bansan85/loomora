using Microsoft.UI.Xaml.Controls;

namespace Loomora.WinUI.Prototype.Pages;

public sealed partial class TransferPage : Page
{
    public TransferPage()
    {
        InitializeComponent();
        Notice.WireAll(this);
        ConnectedList.ItemsSource = SampleData.ConnectedDevices;
        BluetoothList.ItemsSource = SampleData.BluetoothDevices;
    }
}
