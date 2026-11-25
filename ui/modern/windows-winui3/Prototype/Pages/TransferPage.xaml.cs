using System;
using System.Collections.Generic;
using System.Linq;
using Loomora.WinUI.Session;
using Microsoft.UI.Xaml.Controls;

namespace Loomora.WinUI.Prototype.Pages;

public sealed partial class TransferPage : Page
{
    public TransferPage()
    {
        InitializeComponent();
        Notice.WireAll(this);
        // The Transfer section is not available in this version (Session/Unavailable.cs): its buttons are shown
        // disabled with the reason, and the page cannot be reached from the navigation either.
        Unavailable.Apply(ScanButton, "transfer");
        Unavailable.Apply(SendButton, "transfer");
        // No device is discovered in this version: the lists stay empty. The results are the project's own.
        ConnectedList.ItemsSource = Array.Empty<string>();
        BluetoothList.ItemsSource = Array.Empty<string>();
        ResultList.ItemsSource = ResultItems.Read(ProjectState.Session);
        ProfileRadios.SelectionChanged += (sender, e) => Refresh();
        ResultList.SelectionChanged += (sender, e) => Refresh();
        Refresh();
    }

    // The results selected in the list, in the list order.
    private List<ResultRecord> ChosenResults() => ResultList.SelectedItems.OfType<ResultRecord>().ToList();

    // Index 0 is the Light profile, index 1 the Full profile.
    private bool IsLightProfile => ProfileRadios.SelectedIndex != 1;

    // The QR code and the pairing text describe the chosen results and profile; the send button needs a result.
    private void Refresh()
    {
        List<ResultRecord> chosen = ChosenResults();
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
    }

    private static string Count(int number, string noun)
    {
        return number + " " + noun + (number == 1 ? "" : "s");
    }
}
