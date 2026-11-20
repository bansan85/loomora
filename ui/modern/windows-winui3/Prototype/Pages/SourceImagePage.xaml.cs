using Microsoft.UI.Xaml.Controls;

namespace Loomora.WinUI.Prototype.Pages;

public sealed partial class SourceImagePage : Page
{
    public SourceImagePage()
    {
        InitializeComponent();
        Notice.WireAll(this);
    }
}
