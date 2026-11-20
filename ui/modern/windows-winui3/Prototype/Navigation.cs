// Navigation model of the prototype: the three parts, the 13 sections and their pages.
using System;
using System.Collections.Generic;
using Loomora.WinUI.Prototype.Pages;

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

// Part is null for the two transversal sections (project, settings).
internal sealed record Section(string Tag, string Title, Part? Part, bool Planned, Type PageType);

internal static class Navigation
{
    public static readonly Part Create = new Part("create", "Create the project", PartState.Done);
    public static readonly Part NailsStrings = new Part("nails-strings", "Nails and strings", PartState.InProgress);
    public static readonly Part Realisation = new Part("realisation", "Realisation", PartState.NotStarted);

    public static readonly IReadOnlyList<Part> Parts = new[] { Create, NailsStrings, Realisation };

    public static readonly IReadOnlyList<Section> Sections = new[]
    {
        new Section("project", "Project", null, false, typeof(ProjectPage)),
        new Section("source", "Source image", Create, false, typeof(SourceImagePage)),
        new Section("shape", "Support shape", Create, false, typeof(SupportShapePage)),
        new Section("support3d", "3D support (planned)", Create, true, typeof(Support3DPage)),
        new Section("nails", "Nails", NailsStrings, false, typeof(NailsPage)),
        new Section("strings", "Strings and spools", NailsStrings, false, typeof(StringsPage)),
        new Section("compute", "Computation", NailsStrings, false, typeof(ComputePage)),
        new Section("results", "Results", Realisation, false, typeof(ResultsPage)),
        new Section("export", "Export and print", Realisation, false, typeof(ExportPage)),
        new Section("ar", "Augmented reality (planned)", Realisation, true, typeof(ArPage)),
        new Section("transfer", "Transfer", Realisation, false, typeof(TransferPage)),
        new Section("workshop", "Workshop", Realisation, false, typeof(WorkshopPage)),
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
}
