// The checks of the weaving order of the spools of a String: the order the picker keeps when a spool is chosen or unchosen, the
// moves of the order (a spool swaps with its neighbour only, and the ends do not move), and the request, which carries the
// spools in that order. The checks need no window. Called by Settings.SelfTest. Each failing check is added to the list as a
// sentence.
using System;
using System.Collections.Generic;
using System.Linq;
using System.Text.Json.Nodes;
using Loomora.WinUI.Session;

namespace Loomora.WinUI.Prototype.Pages;

internal static class StringOrderSelfTest
{
    internal static void Run(List<string> failures)
    {
        CheckChosenKeepOrder(failures);
        CheckAddedGoesLast(failures);
        CheckUnchosenLeavesOrder(failures);
        CheckMoveSwapsNeighbour(failures);
        CheckEndsDoNotMove(failures);
        CheckRequestSpoolsInOrder(failures);
    }

    // Choosing a spool keeps the places of the chosen ones: the new spool comes last.
    private static void CheckChosenKeepOrder(List<string> failures)
    {
        uint[] order = { 3, 1, 2 };
        uint[] chosen = { 3, 1, 2, 5 };
        IReadOnlyList<uint> after = SpoolOrder.AfterSelection(order, chosen, new uint[] { 5 });
        Expect(failures, after.SequenceEqual(new uint[] { 3, 1, 2, 5 }),
            "choosing a spool must keep the order of the chosen spools and append the new one at the end");
    }

    // A spool chosen with others in the same change still goes after the spools already in the order.
    private static void CheckAddedGoesLast(List<string> failures)
    {
        IReadOnlyList<uint> after = SpoolOrder.AfterSelection(new uint[] { 3, 1 }, new uint[] { 3, 1, 4, 6 }, new uint[] { 6, 4 });
        Expect(failures, after.SequenceEqual(new uint[] { 3, 1, 6, 4 }),
            "spools added in one change must go to the end in the order they were added");
    }

    // Unchoosing a spool removes it, and the others keep their order. A spool chosen again goes to the end.
    private static void CheckUnchosenLeavesOrder(List<string> failures)
    {
        IReadOnlyList<uint> without = SpoolOrder.AfterSelection(new uint[] { 3, 1, 2 }, new uint[] { 1, 2 }, Array.Empty<uint>());
        Expect(failures, without.SequenceEqual(new uint[] { 1, 2 }),
            "unchoosing a spool must remove it and keep the order of the others");
        IReadOnlyList<uint> again = SpoolOrder.AfterSelection(without, new uint[] { 1, 2, 3 }, new uint[] { 3 });
        Expect(failures, again.SequenceEqual(new uint[] { 1, 2, 3 }),
            "a spool chosen again must go to the end of the order");
    }

    // A move swaps the spool with its neighbour only: up with the one before it, down with the one after it.
    private static void CheckMoveSwapsNeighbour(List<string> failures)
    {
        uint[] order = { 3, 1, 2 };
        Expect(failures, SpoolOrder.Moved(order, 1, SpoolStep.Up).SequenceEqual(new uint[] { 1, 3, 2 }),
            "moving a spool up must swap it with the spool before it");
        Expect(failures, SpoolOrder.Moved(order, 1, SpoolStep.Down).SequenceEqual(new uint[] { 3, 2, 1 }),
            "moving a spool down must swap it with the spool after it");
    }

    // The first spool cannot move up and the last cannot move down. A spool not in the order cannot move at all.
    private static void CheckEndsDoNotMove(List<string> failures)
    {
        uint[] order = { 3, 1, 2 };
        Expect(failures, !SpoolOrder.CanMove(order, 3, SpoolStep.Up),
            "the first spool must not be movable up");
        Expect(failures, !SpoolOrder.CanMove(order, 2, SpoolStep.Down),
            "the last spool must not be movable down");
        Expect(failures, SpoolOrder.CanMove(order, 3, SpoolStep.Down) && SpoolOrder.CanMove(order, 2, SpoolStep.Up),
            "a middle or last spool must be movable up, and a first or middle spool down");
        Expect(failures, !SpoolOrder.CanMove(order, 9, SpoolStep.Up) && !SpoolOrder.CanMove(order, 9, SpoolStep.Down),
            "a spool that is not in the order must not be movable");
        Expect(failures, SpoolOrder.Moved(order, 3, SpoolStep.Up).SequenceEqual(order),
            "a move that has no neighbour must leave the order as it is");
    }

    // The request carries every spool of the String, in the order of the String (the first one is woven first).
    private static void CheckRequestSpoolsInOrder(List<string> failures)
    {
        var placement = new StringPlacement(100, new PlacementPoint(0, 0), new PlacementCrop(0, 0, 1, 1));
        var stored = new StringParams(4, "Test", 1, null, null, 2, placement, new uint[] { 3, 1, 2 },
                                      ComputePathParams.Default, string.Empty);
        JsonNode? request = JsonNode.Parse(JobsEntry.RequestText(null, stored));
        uint[] spools = request?["spools"]?.AsArray().Select(node => node!.GetValue<uint>()).ToArray() ?? Array.Empty<uint>();
        Expect(failures, spools.SequenceEqual(new uint[] { 3, 1, 2 }),
            "the request must carry every spool of the String in the order of the String");
    }

    private static void Expect(List<string> failures, bool condition, string what)
    {
        if (!condition)
            failures.Add("string order, " + what);
    }
}
