using Microsoft.UI.Xaml.Controls;

namespace Loomora.WinUI.Prototype.Pages;

public sealed partial class Support3DPage : Page
{
    public Support3DPage()
    {
        InitializeComponent();
        Notice.WireAll(this);
    }
}
