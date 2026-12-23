// The checks of the fixed nail sets that need no project: a run refuses a fill other than Outline and Grid before it reads the
// project, and the dependents dialog names each kind of item. Called by Settings.SelfTest. Each failing check is added to the
// list as a sentence.
using System.Collections.Generic;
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

        Expect(failures, DependentsDialog.ItemText(new DependentItem(Native.KindLayout, 3, "Top")) == "Fixed nail set \"Top\"",
            "a dependent fixed nail set must be named Fixed nail set \"<name>\"");
        Expect(failures, DependentsDialog.ItemText(new DependentItem(Native.KindString, 4, "Border")) == "String \"Border\"",
            "a dependent String must be named String \"<name>\"");
        Expect(failures, DependentsDialog.ItemText(new DependentItem(Native.KindResult, 5, "Shot")) == "Result \"Shot\"",
            "a dependent result must be named Result \"<name>\"");
    }

    // A draft of a circle of 150 mm on frame 1 at offset 0, with the given fill.
    private static FixedSetDraft DraftWithFill(string fill) =>
        new FixedSetDraft(null, 1, "Top", new Prototype.ShapeSpec("Circle", 150, 150, new Prototype.ShapeDetails()), 0, 0, fill,
                          10, 5, 1.2, 2);

    private static void Expect(List<string> failures, bool condition, string what)
    {
        if (!condition)
            failures.Add(what);
    }
}
