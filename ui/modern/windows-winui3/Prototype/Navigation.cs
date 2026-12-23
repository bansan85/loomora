// Navigation model of the prototype: the three parts, the 11 sections and their pages.
using System;
using System.Collections.Generic;
using System.Threading.Tasks;
using Loomora.WinUI.Prototype.Pages;
using Loomora.WinUI.Session;

namespace Loomora.WinUI.Prototype;

// A page with the editor of one element (Supports, Images, Spools). The shell asks it before it leaves the tab, and when the
// tab is clicked again. The editor keeps its element, so the same element is edited when the tab is shown again.
internal interface IEditorTab
{
    // True while an editor is shown (not the list, and not a picker).
    bool EditorOpen { get; }

    // Saves the element (a new one is added) and returns true when the tab can be left. Returns false, with the reason
    // shown, when the element is not saved: the editor and its input are kept.
    Task<bool> TryLeaveEditorAsync();

    // Shows the list of the elements: the editor and the picker are closed.
    void ShowList();
}

// A page with sub-windows (the picker and the editor of Supports, the editor of Images, Spools and String). The header of the shell
// names the sub-window shown after the page title, and a click on the title returns the page to its main window.
internal interface ISubWindowTab
{
    // The name of the sub-window shown, as the page already writes it, or null on the main window.
    string? SubWindowName { get; }

    // Returns the page to its main window, as its back button did: the same save, or none, as that button.
    Task ReturnToMainAsync();
}

// The objects of the first-run flow. The first object of each kind opens the next section (FirstRunFlow.SectionAfter).
internal enum FirstRunObject
{
    Support,
    Image,
    Spool,
}

// The first-run flow. A new project shows the Supports page. The first support shows the Images tab, the first image the
// Spools tab and the first spool the String tab. The flow starts no add action: the + button of each page adds the
// element. An object that is not the first of its kind shows nothing.
internal static class FirstRunFlow
{
    // The section a new project opens.
    public const string StartSection = "supports";

    // The section the flow opens after an object is added, given the number of objects of its kind before the add. Null when
    // the object is not the first of its kind.
    public static string? SectionAfter(FirstRunObject added, int countBefore)
    {
        if (countBefore != 0)
            return null;
        return added switch
        {
            FirstRunObject.Support => "images",
            FirstRunObject.Image => "spools",
            FirstRunObject.Spool => "string",
            _ => throw new ArgumentOutOfRangeException(nameof(added), added, "not an object of the first-run flow"),
        };
    }
}

// Whether an open editor can be left, as the pages decide it. With nothing to save, the editor always leaves. Otherwise the
// reason is the invalid input, or else the state that blocks a save (read-only project, another operation).
internal static class EditorLeave
{
    public static string? RefusalOf(bool hasChanges, string? inputProblem, string? blockedReason) =>
        hasChanges ? (inputProblem ?? blockedReason) : null;
}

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

// Part is null for the two transversal sections (project, settings). The "project" section is the Home page: it stays in the
// navigation whether or not a project is open.
internal sealed record Section(string Tag, string Title, Part? Part, bool Planned, Type PageType);

internal static class Navigation
{
    // Inputs: the data entered once (images, supports, spools). Computation: the jobs built from them.
    public static readonly Part Inputs = new Part("inputs", "Inputs", PartState.InProgress);
    public static readonly Part Computation = new Part("computation", "Computation", PartState.NotStarted);
    public static readonly Part Realisation = new Part("realisation", "Realisation", PartState.NotStarted);

    public static readonly IReadOnlyList<Part> Parts = new[] { Inputs, Computation, Realisation };

    public static readonly IReadOnlyList<Section> Sections = new[]
    {
        new Section("project", "Home", null, false, typeof(HomePage)),
        new Section("supports", "Supports", Inputs, false, typeof(SupportsPage)),
        new Section("images", "Images", Inputs, false, typeof(ImagesPage)),
        new Section("spools", "Spools", Inputs, false, typeof(SpoolsPage)),
        new Section("network", "Network", Computation, false, typeof(NetworkPage)),
        new Section("string", "String", Computation, false, typeof(StringPage)),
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
        { "network", "network" },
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
