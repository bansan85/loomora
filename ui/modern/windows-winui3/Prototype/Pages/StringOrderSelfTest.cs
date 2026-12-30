// The checks of the weaving order of the spools of a String: the order the picker keeps when a spool is chosen or unchosen, the
// moves of the order (a spool swaps with its neighbour only, and the ends do not move), the request, which carries the spools in
// that order, and the move buttons of the Data sub-tab. The order checks need no window, the button checks build a page without
// one. Called by Settings.SelfTest. Each failing check is added to the list as a sentence.
using System;
using System.Collections.Generic;
using System.Linq;
using System.Text.Json.Nodes;
using Loomora.WinUI.Session;
using Microsoft.UI.Xaml.Automation;
using Microsoft.UI.Xaml.Controls;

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
        CheckMoveButtons(failures);
        CheckResetPlacementTagged(failures);
        CheckMoveDisabledWhileEditingDisabled(failures);
        CheckDiameterFollowsOrder(failures);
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
            "a first or middle spool must be movable down, and a middle or last spool up");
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

    // The order list sits under the spool picker, and the move buttons sit under the order list. Each button is named, described and
    // has its id. Each is tagged window, as it has its own handler, and both start disabled with no row selected.
    private static void CheckMoveButtons(List<string> failures)
    {
        var page = new StringPage();
        if (page.FindName("DataPanel") is not StackPanel rail
            || page.FindName("SpoolPicker") is not ListView picker
            || page.FindName("SpoolOrderPanel") is not StackPanel orderPanel
            || page.FindName("SpoolOrderList") is not ListView order
            || page.FindName("SpoolUpButton") is not Button up
            || page.FindName("SpoolDownButton") is not Button down)
        {
            failures.Add("string order, the spool picker, the order list and the move buttons must exist on the page");
            return;
        }
        Expect(failures, rail.Children.IndexOf(orderPanel) > rail.Children.IndexOf(picker),
            "the weaving order must sit under the spool picker");
        Expect(failures, !up.IsEnabled && !down.IsEnabled,
            "the move buttons must start disabled, with no row selected");
        Expect(failures, (up.Tag as string) == "window" && (down.Tag as string) == "window",
            "the move buttons must be tagged window, so the prototype notice is not shown on them");
        Expect(failures, AutomationProperties.GetName(up) == "Move up" && AutomationProperties.GetName(down) == "Move down",
            "the move buttons must be named Move up and Move down");
        Expect(failures, AutomationProperties.GetHelpText(up).Length > 0 && AutomationProperties.GetHelpText(down).Length > 0,
            "the move buttons must have a help text");
        Expect(failures, AutomationProperties.GetAutomationId(up) == "string.spool-up-button"
                         && AutomationProperties.GetAutomationId(down) == "string.spool-down-button",
            "the move buttons must have the ids string.spool-up-button and string.spool-down-button");
        Expect(failures, AutomationProperties.GetAutomationId(order) == "string.spool-order-list",
            "the weaving order must have the id string.spool-order-list");
    }

    // The reset button of the Data sub-tab has its own handler (ResetPlacement_Click), so it is tagged window: the prototype notice
    // would otherwise show "Not connected" on it.
    private static void CheckResetPlacementTagged(List<string> failures)
    {
        var page = new StringPage();
        Expect(failures, page.FindName("ResetPlacementButton") is Button { Tag: "window" },
            "the reset position and size button must be tagged window, as it has its own handler");
    }

    // A run in progress or a read-only project disables the editing controls, so no spool moves, even with a neighbour. The move is
    // allowed again once they are enabled, and never without a row selected.
    private static void CheckMoveDisabledWhileEditingDisabled(List<string> failures)
    {
        uint[] order = { 3, 1, 2 };
        Expect(failures, !SpoolOrder.CanMoveNow(false, order, 1u, SpoolStep.Up) && !SpoolOrder.CanMoveNow(false, order, 1u, SpoolStep.Down),
            "a spool must not move while the editing controls are disabled, during a run or on a read-only project");
        Expect(failures, SpoolOrder.CanMoveNow(true, order, 1u, SpoolStep.Up) && SpoolOrder.CanMoveNow(true, order, 1u, SpoolStep.Down),
            "a spool with a neighbour must move while the editing controls are enabled");
        Expect(failures, !SpoolOrder.CanMoveNow(true, order, null, SpoolStep.Up) && !SpoolOrder.CanMoveNow(true, order, null, SpoolStep.Down),
            "no spool must move when no row is selected");
    }

    // The diameters are listed in the order of the String. A spool the project does not hold is left out.
    private static void CheckDiameterFollowsOrder(List<string> failures)
    {
        (uint Id, double Diameter)[] spools = { (1u, 0.1), (2u, 0.2), (3u, 0.3) };
        var ordered = SpoolOrder.InOrder(new uint[] { 3, 9, 1 }, spools, spool => spool.Id);
        Expect(failures, ordered.Select(spool => spool.Id).SequenceEqual(new uint[] { 3, 1 }),
            "the spools must be listed in the order of the String, and a spool the project does not hold must be left out");
        Expect(failures, ordered.Select(spool => spool.Diameter).SequenceEqual(new double[] { 0.3, 0.1 }),
            "the diameters must follow the order of the String");
    }

    private static void Expect(List<string> failures, bool condition, string what)
    {
        if (!condition)
            failures.Add("string order, " + what);
    }
}
