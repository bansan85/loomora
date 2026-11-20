using Microsoft.UI.Xaml.Controls;

namespace Loomora.WinUI.Prototype.Pages;

public sealed partial class ArPage : Page
{
    public ArPage()
    {
        InitializeComponent();
        Notice.WireAll(this);
    }
}
