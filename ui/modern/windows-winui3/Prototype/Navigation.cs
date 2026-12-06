// Navigation model of the prototype: the three parts, the 14 sections and their pages.
using System;
using System.Collections.Generic;
using Loomora.WinUI.Prototype.Pages;
using Loomora.WinUI.Session;

namespace Loomora.WinUI.Prototype;

internal enum PartState
{
    Done,
    InProgress,
    NotStarted,
}

internal sealed record Part(string Tag, string Title, PartState State)
{
    public string StateText
    {
        get
        {
            switch (State)
            {
                case PartState.Done: return "Done";
                case PartState.InProgress: return "In progress";
                default: return "Not started";
            }
        }
    }
}

// Part is null for the two transversal sections (project, settings). The "project" section is the Home page: it is in the
// navigation while there is no project, and leaves it once one is open (ShellWindow).
internal sealed record Section(string Tag, string Title, Part? Part, bool Planned, Type PageType);

internal static class Navigation
{
    // Inputs: the data entered once (images, supports, nail layouts, spools). Computation: the jobs built from them.
    public static readonly Part Inputs = new Part("inputs", "Inputs", PartState.InProgress);
    public static readonly Part Computation = new Part("computation", "Computation", PartState.NotStarted);
    public static readonly Part Realisation = new Part("realisation", "Realisation", PartState.NotStarted);

    public static readonly IReadOnlyList<Part> Parts = new[] { Inputs, Computation, Realisation };

    public static readonly IReadOnlyList<Section> Sections = new[]
    {
        new Section("project", "Home", null, false, typeof(HomePage)),
        new Section("images", "Images", Inputs, false, typeof(ImagesPage)),
        new Section("supports", "Supports", Inputs, false, typeof(SupportsPage)),
        new Section("layouts", "Nail layouts", Inputs, false, typeof(LayoutsPage)),
        new Section("spools", "Spools", Inputs, false, typeof(SpoolsPage)),
        new Section("network", "Network", Computation, false, typeof(NetworkPage)),
        new Section("composition", "Composition", Computation, false, typeof(CompositionPage)),
        new Section("computenails", "Compute nails", Computation, false, typeof(ComputeNailsPage)),
        new Section("compute", "Compute path", Computation, false, typeof(ComputePage)),
        new Section("workshop", "Workshop", Realisation, false, typeof(WorkshopPage)),
        new Section("positioning", "Nail positioning", Realisation, false, typeof(PositioningPage)),
        new Section("pathexport", "Path export", Realisation, false, typeof(PathExportPage)),
        new Section("transfer", "Transfer", Realisation, false, typeof(TransferPage)),
        new Section("settings", "Settings", null, false, typeof(SettingsPage)),
    };

    public static Section? Find(string? tag)
    {
        foreach (Section section in Sections)
        {
            if (section.Tag == tag)
                return section;
        }
        return null;
    }

    public static Type? PageTypeOf(string? tag)
    {
        return Find(tag)?.PageType;
    }

    // The sections shown in the navigation but not available in this version, with the id of their feature
    // in Session/Unavailable.cs (which holds the reason). Such a section is disabled and never navigated to.
    private static readonly IReadOnlyDictionary<string, string> UnavailableSections = new Dictionary<string, string>
    {
        { "transfer", "transfer" },
    };

    // The reason a section is not available, or null when it is available.
    public static string? UnavailableReasonOf(string? tag)
    {
        if (tag == null || !UnavailableSections.TryGetValue(tag, out string? featureId))
            return null;
        return Unavailable.Find(featureId)?.Reason;
    }
}
