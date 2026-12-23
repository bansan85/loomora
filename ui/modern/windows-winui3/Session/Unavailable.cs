// The one table of the disabled features: each is shown disabled (not hidden), with its
// reason as help text, and listed under Settings > Features not available here.
// Source: docs/implementation/specs/004-winui3-functional-ui/contracts/ui-session.md.
using System;
using System.Collections.Generic;
using System.Linq;
using Microsoft.UI.Xaml.Automation;
using Microsoft.UI.Xaml.Controls;

namespace Loomora.WinUI.Session;

internal sealed record UnavailableFeature(string Id, string Location, string Reason);

internal static class Unavailable
{
    public static IReadOnlyList<UnavailableFeature> All { get; } = new[]
    {
        new UnavailableFeature("network.remote", "Network: \"A remote server\" and its controls",
            "Remote computation is not available in this version."),
        new UnavailableFeature("positioning.ar", "Nail positioning: Augmented reality group",
            "Augmented reality placement is not available in this version."),
        new UnavailableFeature("network", "Network section",
            "Network computation is not available in this version."),
        new UnavailableFeature("transfer", "Transfer section",
            "Transfer to a phone or a machine is not available in this version."),
        new UnavailableFeature("support.3d", "Supports: 3D support choice and actions on a 3D frame",
            "3D supports are planned and not available in this version."),
        new UnavailableFeature("support.csv", "Supports: Choose CSV file for the CSV coordinates shape",
            "CSV coordinates supports are not available in this version."),
        new UnavailableFeature("nails.nailing-area-csv", "Supports: Fixed nails, Nailing area: CSV coordinates",
            "Reading a CSV file is not available in this version."),
        new UnavailableFeature("workshop.voice-mode", "Workshop: Voice mode",
            "Speech recognition is not available in this version."),
        new UnavailableFeature("settings.voice", "Settings: Voice option",
            "Spoken narration is not available in this version."),
        new UnavailableFeature("settings.language", "Settings: Language option",
            "Only English is available in this version."),
        new UnavailableFeature("home.quick-tour", "Home: Quick tour",
            "The quick tour will come in a later version."),
        new UnavailableFeature("home.long-tour", "Home: Long tour",
            "The long tour will come in a later version."),
    };

    public static UnavailableFeature? Find(string id) => All.FirstOrDefault(f => f.Id == id);

    // Shows a control of the feature `id` disabled, never hidden: its reason is its help text and ends the accessible
    // name the page gave the control. Called once per control, when its page is built.
    public static void Apply(Control control, string id)
    {
        string reason = (Find(id) ?? throw new ArgumentException("Unknown unavailable feature: " + id, nameof(id))).Reason;
        string name = AutomationProperties.GetName(control);
        control.IsEnabled = false;
        AutomationProperties.SetHelpText(control, reason);
        AutomationProperties.SetName(control, name.Length == 0 ? reason : name + ". " + reason);
    }
}
