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
        };
        Unloaded += (sender, e) => ProjectState.Changed -= ProjectState_Changed;
        ApplyState();
    }

    private void ProjectState_Changed(object? sender, EventArgs e) => ApplyState();

    // The read-only state of the choice, then the saved choice.
    private void ApplyState()
    {
        ReadOnly.Apply(LocationRadios, Session);
        SaveLocalChoice();
    }

    // "This device" is the choice the page shows, so it is saved as network.mode "local" when the project does not hold
    // it yet. Nothing is written into a light project, or while another operation of the session runs.
    private async void SaveLocalChoice()
    {
        if (_saving || !Session.HasProject || Session.IsReadOnly || Session.IsBusy ||
            JobsEntry.NetworkMode(Session) == JobsEntry.LocalNetwork)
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
