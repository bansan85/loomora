using System.Collections.Generic;
using System.Linq;
using Microsoft.UI.Xaml;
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
        ResultList.ItemsSource = SampleData.PathRows;
        ProfileRadios.SelectionChanged += (sender, e) => Refresh();
        ResultList.SelectionChanged += (sender, e) => Refresh();
        Refresh();
    }

    // The results selected in the list, in the list order.
    private List<PathRow> ChosenResults() => ResultList.SelectedItems.OfType<PathRow>().ToList();

    // Index 0 is the Light profile, index 1 the Full profile.
    private bool IsLightProfile => ProfileRadios.SelectedIndex != 1;

    // The QR code and the pairing text describe the chosen results and profile; the send button needs a result.
    private void Refresh()
    {
        List<PathRow> chosen = ChosenResults();
        string profile = IsLightProfile ? "Light profile" : "Full profile";

        if (chosen.Count == 0)
        {
            QrText.Text = "QR code placeholder\nNo result chosen";
            ResultsText.Text = "Choose at least one result to send.";
        }
        else
        {
            string names = string.Join(", ", chosen.Select(result => result.Name));
            QrText.Text = "QR code placeholder\n" + Count(chosen.Count, "result") + ", " + profile;
            ResultsText.Text = "Sends " + Count(chosen.Count, "result") + " (" + names + ") with the " + profile + ".";
        }

        SendButton.IsEnabled = chosen.Count > 0;
    }

    // Bluetooth always sends the chosen results with the Light profile, whatever the export profile above.
    private void SendSelected_Click(object sender, RoutedEventArgs e)
    {
        List<PathRow> chosen = ChosenResults();
        if (chosen.Count == 0)
            return;

        string names = string.Join(", ", chosen.Select(result => result.Name));
        ShellWindow.Current?.Notify("Sending " + Count(chosen.Count, "result") + " (" + names
            + ") over Bluetooth with the Light profile. " + Notice.Disclaimer);
    }

    private static string Count(int number, string noun)
    {
        return number + " " + noun + (number == 1 ? "" : "s");
    }
}
