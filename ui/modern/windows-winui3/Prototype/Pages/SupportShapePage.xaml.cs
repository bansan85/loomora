using Microsoft.UI.Xaml.Controls;

namespace Loomora.WinUI.Prototype.Pages;

public sealed partial class SupportShapePage : Page
{
    public SupportShapePage()
    {
        InitializeComponent();
        Notice.WireAll(this);
    }
}
