// The one table of the disabled features: each is shown disabled (not hidden), with its
// reason as help text, and listed under Settings > Features not available here.
// Source: specs/004-winui3-functional-ui/contracts/ui-session.md.
using System.Collections.Generic;
using System.Linq;

namespace Loomora.WinUI.Session;

internal sealed record UnavailableFeature(string Id, string Location, string Reason);

internal static class Unavailable
{
    public static IReadOnlyList<UnavailableFeature> All { get; } = new[]
    {
        new UnavailableFeature("network.remote", "Network: \"A remote server\" and its controls",
            "Remote computation is not available in this version."),
        new UnavailableFeature("nails.generate", "Compute nails: Generate nails",
            "The nail positioning algorithms are not available in this version."),
        new UnavailableFeature("compute.start", "Compute path: Start computation",
            "The path computation algorithms are not available in this version."),
        new UnavailableFeature("positioning.ar", "Nail positioning: Augmented reality group",
            "Augmented reality placement is not available in this version."),
        new UnavailableFeature("transfer", "Transfer section",
            "Transfer to a phone or a machine is not available in this version."),
        new UnavailableFeature("support.3d", "Supports: 3D support choice and actions on a 3D frame",
            "3D supports are planned and not available in this version."),
        new UnavailableFeature("workshop.voice-mode", "Workshop: Voice mode",
            "Speech recognition is not available in this version."),
        new UnavailableFeature("settings.voice", "Settings: Voice option",
            "Spoken narration is not available in this version."),
        new UnavailableFeature("settings.language", "Settings: Language option",
            "Only English is available in this version."),
    };

    public static UnavailableFeature? Find(string id) => All.FirstOrDefault(f => f.Id == id);
}
