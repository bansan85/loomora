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
        CheckStoredOptions(failures);
        CheckStoredFill(failures);
        CheckWrittenFill(failures);
        CheckRunMesh(failures);
        CheckRunRequest(failures);
        CheckEmptyRunWrites(failures);
        CheckCandidateEdited(failures);
        CheckEditCarriesTypedValues(failures);
        CheckNewSetIsValuesFirst(failures);

        Expect(failures, DependentsDialog.ItemText(new DependentItem(Native.KindLayout, 3, "Top")) == "Fixed nail set \"Top\"",
            "a dependent fixed nail set must be named Fixed nail set \"<name>\"");
        Expect(failures, DependentsDialog.ItemText(new DependentItem(Native.KindString, 4, "Border")) == "String \"Border\"",
            "a dependent String must be named String \"<name>\"");
        Expect(failures, DependentsDialog.ItemText(new DependentItem(Native.KindResult, 5, "Shot")) == "Result \"Shot\"",
            "a dependent result must be named Result \"<name>\"");
        CheckDependentLines(failures);
    }

    // The dialog shows one line per dependent, in the order the backend gives: the Strings and results by name, or by identifier when
    // the item has no name. No dependent gives no line.
    private static void CheckDependentLines(List<string> failures)
    {
        var items = new List<DependentItem>
        {
            new DependentItem(Native.KindString, 4, "Border"),
            new DependentItem(Native.KindResult, 5, string.Empty),
            new DependentItem(Native.KindResult, 6, "Shot"),
        };
        IReadOnlyList<string> lines = DependentsDialog.ListLines(items);
        Expect(failures, lines.Count == 3 && lines[0] == "String \"Border\"" && lines[1] == "Result 5" && lines[2] == "Result \"Shot\"",
            "the dependents dialog must list one line per dependent, in the order given, each named or else by identifier");
        Expect(failures, DependentsDialog.ListLines(new List<DependentItem>()).Count == 0,
            "a removal with no dependent must list no line");
    }

    // A stored set without the outline and method members reads unchecked and grid, and one with them reads them (LayoutStore.ParseParams).
    private static void CheckStoredOptions(List<string> failures)
    {
        byte[] without = Encoding.UTF8.GetBytes("{\"layouts\":{\"3\":{\"min_distance_mm\":10,\"nail_diameter_mm\":1.2}}}");
        byte[] stored = Encoding.UTF8.GetBytes("{\"layouts\":{\"3\":{\"min_distance_mm\":10,\"nail_diameter_mm\":1.2,\"outline\":true," +
                                               "\"method\":\"delaunay\"}}}");
        byte[] grid = Encoding.UTF8.GetBytes("{\"layouts\":{\"3\":{\"min_distance_mm\":10,\"nail_diameter_mm\":1.2,\"method\":\"grid\"}}}");
        Expect(failures, !LayoutStore.ParseParams(without, 3).Outline,
            "a stored fixed nail set without the outline member must read unchecked");
        Expect(failures, LayoutStore.ParseParams(without, 3).Method == "grid",
            "a stored fixed nail set without the method member must read the grid placement");
        Expect(failures, LayoutStore.ParseParams(stored, 3) is { Outline: true, Method: "delaunay" },
            "a stored fixed nail set with outline true and method delaunay must read both");
        Expect(failures, LayoutStore.ParseParams(grid, 3).Method == "grid",
            "a stored fixed nail set with method grid must read the grid placement");
    }

    // A stored set reads its fill (interior, else outline) and its grid spacing (the default 10 mm when the entry has none).
    private static void CheckStoredFill(List<string> failures)
    {
        byte[] interior = Encoding.UTF8.GetBytes("{\"layouts\":{\"3\":{\"min_distance_mm\":10,\"nail_diameter_mm\":1.2,\"fill\":\"interior\"," +
                                                 "\"grid_spacing_mm\":20}}}");
        byte[] outline = Encoding.UTF8.GetBytes("{\"layouts\":{\"3\":{\"min_distance_mm\":10,\"nail_diameter_mm\":1.2,\"fill\":\"outline\"}}}");
        byte[] absent = Encoding.UTF8.GetBytes("{\"layouts\":{\"3\":{\"min_distance_mm\":10,\"nail_diameter_mm\":1.2}}}");
        Expect(failures, LayoutStore.ParseParams(interior, 3).Fill == "interior",
            "a stored fixed nail set with the fill interior must read the Interior fill");
        Expect(failures, LayoutStore.ParseParams(outline, 3).Fill == "outline" && LayoutStore.ParseParams(absent, 3).Fill == "outline",
            "a stored fixed nail set with the fill outline, or with no fill member, must read the Outline fill");
        Expect(failures, LayoutStore.ParseParams(interior, 3).GridSpacingMm == 20,
            "a stored fixed nail set with grid_spacing_mm 20 must read the grid spacing 20");
        Expect(failures, LayoutStore.ParseParams(absent, 3).GridSpacingMm == 10,
            "a stored fixed nail set with no grid_spacing_mm member must read the default grid spacing of 10 mm");
    }

    // The entry the store writes holds the fill token and the grid spacing, and reads back the same. A null fill keeps the member the
    // entry holds (a rename gives none).
    private static void CheckWrittenFill(List<string> failures)
    {
        var entry = new JsonObject();
        using NailSet nails = NailSet.Empty();
        LayoutStore.WriteParams(entry, new LayoutEdit(null, 1, "Top", nails, 10, 1.2, Fill: "interior", GridSpacingMm: 20));
        Expect(failures, entry["fill"]?.GetValue<string>() == "interior" && entry["grid_spacing_mm"]?.GetValue<double>() == 20,
            "the entry written for an Interior set must hold the fill interior and the grid spacing 20");
        var root = new JsonObject { ["layouts"] = new JsonObject { ["3"] = entry } };
        LayoutParams read = LayoutStore.ParseParams(Encoding.UTF8.GetBytes(root.ToJsonString()), 3);
        Expect(failures, read.Fill == "interior" && read.GridSpacingMm == 20,
            "an entry written for an Interior set must read back as the Interior fill with the grid spacing 20");

        var outlined = new JsonObject();
        LayoutStore.WriteParams(outlined, new LayoutEdit(null, 1, "Top", nails, 10, 1.2, Fill: "outline", GridSpacingMm: 10));
        Expect(failures, outlined["fill"]?.GetValue<string>() == "outline" && outlined["grid_spacing_mm"]?.GetValue<double>() == 10,
            "the entry written for an Outline set must hold the fill outline and its grid spacing");

        LayoutStore.WriteParams(entry, new LayoutEdit(null, 1, "Top", nails, 10, 1.2));
        Expect(failures, entry["fill"]?.GetValue<string>() == "interior" && entry["grid_spacing_mm"]?.GetValue<double>() == 20,
            "an edit with no fill and no grid spacing must keep the fill and the grid spacing the entry holds");
    }

    // The mesh of an Interior run follows the placement, and the check box is the outline flag whatever the placement: Delaunay runs
    // the Delaunay mesh, grid the adaptive grid, and each takes the flag when the box is checked (RunMeshOf). The Outline fill runs
    // the adaptive grid with no flag, whatever the placement and the check box.
    private static void CheckRunMesh(List<string> failures)
    {
        Expect(failures, FixedNailsSession.RunMeshOf("interior", "delaunay", true) == ("delaunay_triangulation", true),
            "an Interior fixed nail set with Delaunay and the outline must run the Delaunay mesh with the outline flag");
        Expect(failures, FixedNailsSession.RunMeshOf("interior", "delaunay", false) == ("delaunay_triangulation", false),
            "an Interior fixed nail set with Delaunay alone must run the Delaunay mesh with no outline flag");
        Expect(failures, FixedNailsSession.RunMeshOf("interior", "grid", true) == ("adaptive_grid", true),
            "an Interior fixed nail set with the grid and the outline must run the adaptive grid with the outline flag");
        Expect(failures, FixedNailsSession.RunMeshOf("interior", "grid", false) == ("adaptive_grid", false),
            "an Interior fixed nail set with the grid alone must run the adaptive grid with no outline flag");
        Expect(failures, FixedNailsSession.RunMeshOf("outline", "delaunay", true) == ("adaptive_grid", false)
            && FixedNailsSession.RunMeshOf("outline", "grid", false) == ("adaptive_grid", false),
            "the Outline fill must run with no outline flag and no mesh change, whatever the placement and the check box");
    }

    // The run request of a set: the top-level outline flag when the box is checked on the Interior fill, and the mesh of the placement.
    private static void CheckRunRequest(List<string> failures)
    {
        var layout = new LayoutParams(10, 1.2, Stored: true);
        JsonObject delaunayOutlined = RequestOf(DraftWithFill("interior", true, "delaunay"), layout);
        JsonObject gridOutlined = RequestOf(DraftWithFill("interior", true, "grid"), layout);
        JsonObject delaunayAlone = RequestOf(DraftWithFill("interior", false, "delaunay"), layout);
        JsonObject outlined = RequestOf(DraftWithFill("outline", true, "delaunay"), layout);
        Expect(failures, delaunayOutlined["outline"]?.GetValue<bool>() == true
            && delaunayOutlined["placement"]?.GetValue<string>() == "mesh"
            && delaunayOutlined["mesh"]?["method"]?.GetValue<string>() == "delaunay_triangulation"
            && delaunayOutlined["mesh"]?["contours"]?.GetValue<bool>() == false,
            "a Delaunay Interior run request with the outline must hold the outline flag and the Delaunay mesh with no contours");
        Expect(failures, gridOutlined["outline"]?.GetValue<bool>() == true
            && gridOutlined["mesh"]?["method"]?.GetValue<string>() == "adaptive_grid",
            "a grid Interior run request with the outline must hold the outline flag and the adaptive grid");
        Expect(failures, delaunayAlone["outline"] == null
            && delaunayAlone["mesh"]?["method"]?.GetValue<string>() == "delaunay_triangulation",
            "a Delaunay Interior run request without the outline must hold no outline flag");
        Expect(failures, outlined["outline"] == null && outlined["placement"]?.GetValue<string>() == "outline"
            && outlined["mesh"]?["method"]?.GetValue<string>() == "adaptive_grid",
            "an Outline run request must hold no outline flag and no mesh change");
    }

    // A run that finds no nail writes the empty set, so the nails the set holds are cleared. The edit of a stored set names the set.
    private static void CheckEmptyRunWrites(List<string> failures)
    {
        using NailSet none = NailSet.Empty();
        LayoutEdit added = FixedNailsSession.EditOf(DraftWithFill("outline"), null, none, writesNails: true);
        Expect(failures, added.WritesNails && added.Nails.Count == 0,
            "a successful run with no nail must write the empty set, so that the nails of the layout are cleared");
        var stored = new LayoutInfo(3, "Top", 1, false, 4, "{}");
        LayoutEdit saved = FixedNailsSession.EditOf(DraftWithFill("outline"), stored, none, writesNails: true);
        Expect(failures, saved.WritesNails && saved.Nails.Count == 0 && saved.Existing == stored,
            "a successful run with no nail on a stored fixed nail set must write the empty set over the nails the set holds");
    }

    // The edit of a set takes the typed count as its maximum number of nails, and the typed offset in the same edit.
    private static void CheckEditCarriesTypedValues(List<string> failures)
    {
        using NailSet none = NailSet.Empty();
        FixedSetDraft draft = DraftWithFill("outline") with { OffsetXmm = 3, OffsetYmm = 4 };
        LayoutEdit edit = FixedNailsSession.EditOf(draft, null, none, writesNails: true);
        Expect(failures, edit.MaxNails == draft.Count,
            "the edit of a fixed nail set must carry the typed number of nails, not the number the layout held");
        Expect(failures, edit.Offset == (3.0, 4.0),
            "the edit of a fixed nail set must carry the typed offset, so that it is stored with the values");
        LayoutEdit valuesOnly = FixedNailsSession.EditOf(draft, null, none, writesNails: false);
        Expect(failures, !valuesOnly.WritesNails && valuesOnly.MaxNails == draft.Count,
            "a save of the values alone must keep the nails of the set and still carry the typed values");
    }

    // A new set is made with its name and values and no nail, before any run starts (the edit adds the set).
    private static void CheckNewSetIsValuesFirst(List<string> failures)
    {
        using NailSet none = NailSet.Empty();
        LayoutEdit created = FixedNailsSession.EditOf(DraftWithFill("outline"), null, none, writesNails: true);
        Expect(failures, created.Existing == null && created.Name == "Top" && created.Nails.Count == 0,
            "a new fixed nail set must be made with its name and values and no nail, before any run");
    }

    // The run request of a draft as the placement check and run take it (JobsEntry.PlacementJson always returns an object).
    private static JsonObject RequestOf(FixedSetDraft draft, LayoutParams layout) =>
        (JsonObject)JsonNode.Parse(JobsEntry.PlacementJson(FixedNailsSession.ParametersOf(draft), layout, false))!;

    // A draft of a circle of 150 mm on frame 1 at offset 0, with the given fill, check box and placement.
    private static FixedSetDraft DraftWithFill(string fill, bool outline = false, string method = "delaunay") =>
        new FixedSetDraft(null, 1, "Top", new Prototype.ShapeSpec("Circle", 150, 150, new Prototype.ShapeDetails()), 0, 0, fill,
                          10, 5, 1.2, 2, outline, method);

    // A candidate offset check marks the project edited only when the stored offset could not be put back: the candidate then
    // stays in the editor. A put-back that succeeds, whatever the check answered, marks nothing.
    private static void CheckCandidateEdited(List<string> failures)
    {
        Expect(failures, !CompositionFitBackend.MustMarkEdited(restoreCode: 0),
            "a candidate offset check whose stored offset is put back must not mark the project edited");
        Expect(failures, CompositionFitBackend.MustMarkEdited(restoreCode: 1),
            "a candidate offset check whose stored offset cannot be put back must mark the project edited");
    }

    private static void Expect(List<string> failures, bool condition, string what)
    {
        if (!condition)
            failures.Add(what);
    }
}
