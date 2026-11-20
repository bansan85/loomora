using Microsoft.UI.Xaml.Controls;

namespace Loomora.WinUI.Prototype.Pages;

public sealed partial class NailsPage : Page
{
    public NailsPage()
    {
        InitializeComponent();
        Notice.WireAll(this);
        NailList.ItemsSource = SampleData.Nails;
        NailList.SelectedIndex = 0;
    }

    // Shows the position of the selected nail in the panel (local state, no notice).
    private void NailList_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        if (NailList.SelectedItem is NailRow nail)
        {
            SelectedX.Text = nail.X.ToString();
            SelectedY.Text = nail.Y.ToString();
            SelectedLabel.Text = "Nail " + nail.Id.ToString();
        }
    }
}
