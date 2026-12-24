// The checks of the fixed nail sets that need no project: a run refuses a fill other than Outline and Interior before it reads the
// project, and the dependents dialog names each kind of item. Called by Settings.SelfTest. Each failing check is added to the
// list as a sentence.
using System.Collections.Generic;
using System.Text;
using System.Text.Json.Nodes;
using System.Threading;

namespace Loomora.WinUI.Session;

internal static class FixedNailsSelfTest
{
    private const string FillReason = "Choose a fill: outline or interior.";

    internal static void Run(List<string> failures)
    {
        // The refusal comes before any read of the session, so no session is needed.
        var session = new FixedNailsSession(null!, null!);
        foreach (string fill in new[] { "edge", "density", "motif", "mesh", string.Empty })
        {
            FillRunResult run = session.RunFixedFillAsync(DraftWithFill(fill), CancellationToken.None).GetAwaiter().GetResult();
            Expect(failures, !run.Succeeded && run.Report == FillReason,
                "a fixed nail set run must refuse the fill \"" + fill + "\" with the reason of the fills");
        }
        CheckStoredOutline(failures);
        CheckRunMesh(failures);
        CheckRunRequest(failures);

        Expect(failures, DependentsDialog.ItemText(new DependentItem(Native.KindLayout, 3, "Top")) == "Fixed nail set \"Top\"",
            "a dependent fixed nail set must be named Fixed nail set \"<name>\"");
        Expect(failures, DependentsDialog.ItemText(new DependentItem(Native.KindString, 4, "Border")) == "String \"Border\"",
            "a dependent String must be named String \"<name>\"");
        Expect(failures, DependentsDialog.ItemText(new DependentItem(Native.KindResult, 5, "Shot")) == "Result \"Shot\"",
            "a dependent result must be named Result \"<name>\"");
    }

    // A stored set without the outline member reads unchecked, and one with outline true reads checked (LayoutStore.ParseParams).
    private static void CheckStoredOutline(List<string> failures)
    {
        byte[] without = Encoding.UTF8.GetBytes("{\"layouts\":{\"3\":{\"min_distance_mm\":10,\"nail_diameter_mm\":1.2}}}");
        byte[] combined = Encoding.UTF8.GetBytes("{\"layouts\":{\"3\":{\"min_distance_mm\":10,\"nail_diameter_mm\":1.2,\"outline\":true}}}");
        Expect(failures, !LayoutStore.ParseParams(without, 3).Outline,
            "a stored fixed nail set without the outline member must read unchecked");
        Expect(failures, LayoutStore.ParseParams(combined, 3).Outline,
            "a stored fixed nail set with outline true must read checked");
    }

    // The Interior fill follows the check box: combined with the outline it runs the Delaunay mesh with the outline flag, alone the
    // adaptive grid without it. The Outline fill runs as before, with no flag (RunMeshOf).
    private static void CheckRunMesh(List<string> failures)
    {
        Expect(failures, FixedNailsSession.RunMeshOf("interior", true) == ("delaunay_triangulation", true),
            "an Interior fixed nail set combined with the outline must run the Delaunay mesh with the outline flag");
        Expect(failures, FixedNailsSession.RunMeshOf("interior", false) == ("adaptive_grid", false),
            "an Interior fixed nail set alone must run the adaptive grid with no outline flag");
        Expect(failures, FixedNailsSession.RunMeshOf("outline", true) == ("adaptive_grid", false)
            && FixedNailsSession.RunMeshOf("outline", false) == ("adaptive_grid", false),
            "the Outline fill must run with no outline flag, whatever the check box");
    }

    // The run request of a set: the top-level outline flag and the Delaunay mesh when combined, no flag otherwise.
    private static void CheckRunRequest(List<string> failures)
    {
        var layout = new LayoutParams(10, 1.2, Stored: true);
        JsonObject combined = RequestOf(DraftWithFill("interior", true), layout);
        JsonObject alone = RequestOf(DraftWithFill("interior", false), layout);
        JsonObject outlined = RequestOf(DraftWithFill("outline", true), layout);
        Expect(failures, combined["outline"]?.GetValue<bool>() == true
            && combined["placement"]?.GetValue<string>() == "mesh"
            && combined["mesh"]?["method"]?.GetValue<string>() == "delaunay_triangulation"
            && combined["mesh"]?["contours"]?.GetValue<bool>() == false,
            "a combined Interior run request must hold the outline flag and the Delaunay mesh with no contours");
        Expect(failures, alone["outline"] == null && alone["mesh"]?["method"]?.GetValue<string>() == "adaptive_grid",
            "an Interior run request alone must hold the adaptive grid and no outline flag");
        Expect(failures, outlined["outline"] == null && outlined["placement"]?.GetValue<string>() == "outline",
            "an Outline run request must hold no outline flag");
    }

    // The run request of a draft as the placement check and run take it (JobsEntry.PlacementJson always returns an object).
    private static JsonObject RequestOf(FixedSetDraft draft, LayoutParams layout) =>
        (JsonObject)JsonNode.Parse(JobsEntry.PlacementJson(FixedNailsSession.ParametersOf(draft), layout, false))!;

    // A draft of a circle of 150 mm on frame 1 at offset 0, with the given fill and check box.
    private static FixedSetDraft DraftWithFill(string fill, bool outline = false) =>
        new FixedSetDraft(null, 1, "Top", new Prototype.ShapeSpec("Circle", 150, 150, new Prototype.ShapeDetails()), 0, 0, fill,
                          10, 5, 1.2, 2, outline);

    private static void Expect(List<string> failures, bool condition, string what)
    {
        if (!condition)
            failures.Add(what);
    }
}
