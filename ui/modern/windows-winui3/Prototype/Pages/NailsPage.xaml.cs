using Microsoft.UI.Xaml.Controls;

namespace Loomora.WinUI.Prototype.Pages;

public sealed partial class NailsPage : Page
{
    public NailsPage()
    {
        InitializeComponent();
        Notice.WireAll(this);
    }
}
