// The checks of the fixed nail sets that need no project: a run refuses a fill other than Outline and Grid before it reads the
// project, and the dependents dialog names each kind of item. Called by Settings.SelfTest. Each failing check is added to the
// list as a sentence.
using System.Collections.Generic;
using System.Text;
using System.Threading;

namespace Loomora.WinUI.Session;

internal static class FixedNailsSelfTest
{
    private const string FillReason = "Choose a fill: outline or grid.";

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

    // A draft of a circle of 150 mm on frame 1 at offset 0, with the given fill.
    private static FixedSetDraft DraftWithFill(string fill) =>
        new FixedSetDraft(null, 1, "Top", new Prototype.ShapeSpec("Circle", 150, 150, new Prototype.ShapeDetails()), 0, 0, fill,
                          10, 5, 1.2, 2, false);

    private static void Expect(List<string> failures, bool condition, string what)
    {
        if (!condition)
            failures.Add(what);
    }
}
