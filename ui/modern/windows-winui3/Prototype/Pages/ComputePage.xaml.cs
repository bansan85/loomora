using Microsoft.UI.Xaml.Controls;

namespace Loomora.WinUI.Prototype.Pages;

public sealed partial class ComputePage : Page
{
    public ComputePage()
    {
        InitializeComponent();
        Notice.WireAll(this);
    }
}
