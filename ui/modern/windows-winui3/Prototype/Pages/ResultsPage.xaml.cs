using Microsoft.UI.Xaml.Controls;

namespace Loomora.WinUI.Prototype.Pages;

public sealed partial class ResultsPage : Page
{
    public ResultsPage()
    {
        InitializeComponent();
        Notice.WireAll(this);
    }
}
