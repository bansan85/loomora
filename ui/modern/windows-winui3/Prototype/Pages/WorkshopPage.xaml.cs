using Microsoft.UI.Xaml.Controls;

namespace Loomora.WinUI.Prototype.Pages;

public sealed partial class WorkshopPage : Page
{
    public WorkshopPage()
    {
        InitializeComponent();
        Notice.WireAll(this);
    }
}
