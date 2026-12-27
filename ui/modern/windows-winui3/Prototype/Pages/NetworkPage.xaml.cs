using System;
using Loomora.WinUI.Session;
using Microsoft.UI.Xaml.Controls;

namespace Loomora.WinUI.Prototype.Pages;

// The Network page (spec 004, T085): the computation runs on this device, the only location the project accepts
// (network.mode "local", ADR 0025). "A remote server" and its controls are unavailable in this version: shown
// disabled, with their reason from Session/Unavailable.cs. The choice is an editing control: read-only with a light
// project (FR-005).
public sealed partial class NetworkPage : Page
{
    private static ProjectSession Session => ProjectState.Session;

    // A save of the choice is running (one at a time).
    private bool _saving;

    public NetworkPage()
    {
        InitializeComponent();
        Notice.WireAll(this);
        Unavailable.Apply(RemoteRadio, "network.remote");
        Unavailable.Apply(ServerAddressBox, "network.remote");
        Unavailable.Apply(ConnectButton, "network.remote");
        Unavailable.Apply(DisconnectButton, "network.remote");
        Unavailable.Apply(TlsToggle, "network.remote");
        RemoteReasonText.Text = Unavailable.Find("network.remote")!.Reason;
        // The page is cached by its frame: it listens to the project state only while it is shown.
        Loaded += (sender, e) =>
        {
            ProjectState.Changed -= ProjectState_Changed;
            ProjectState.Changed += ProjectState_Changed;
            ApplyState();
            SaveLocalChoice();
        };
        Unloaded += (sender, e) => ProjectState.Changed -= ProjectState_Changed;
        // The initial selection (This device) raises no SelectionChanged: the mode is written when the page shows (Loaded).
        LocationRadios.SelectionChanged += LocationRadios_SelectionChanged;
        ApplyState();
    }

    private void ProjectState_Changed(object? sender, EventArgs e) => ApplyState();

    // Showing the page writes nothing: the choice is saved only when the user changes it.
    private void LocationRadios_SelectionChanged(object sender, SelectionChangedEventArgs e) => SaveLocalChoice();

    // The read-only state of the choice.
    private void ApplyState()
    {
        ReadOnly.Apply(LocationRadios, Session);
    }

    // Saves the choice "This device" as network.mode "local" when the page shows and the mode is absent or another one, and when the
    // user changes the choice. Nothing is written into a light project, or while another operation of the session runs.
    private async void SaveLocalChoice()
    {
        if (_saving || !Session.HasProject || Session.IsReadOnly || Session.IsBusy ||
            !JobsEntry.NetworkModeNeedsWrite(JobsEntry.NetworkMode(Session), JobsEntry.LocalNetwork))
            return;
        _saving = true;
        try
        {
            (SessionResult result, string? problem) = await JobsEntry.SetNetworkModeAsync(Session, JobsEntry.LocalNetwork);
            if (!result.Succeeded && !result.Cancelled)
                Notice.Error("Save the computation location", problem ?? result.Reason, result.Unchanged,
                             "Open the Network page again when the project can be changed.");
        }
        finally
        {
            _saving = false;
        }
    }
}
