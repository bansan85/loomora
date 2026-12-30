// The checks of the resize of an outline by its handles that need no UI (OutlineHandles.Resized), and of the offset a nailing area
// takes after a resize on the stage (JobStage.AreaOffsetAfter). Called by Settings.SelfTest. Each failing check is added to the
// list as a sentence.
using System;
using System.Collections.Generic;
using Windows.Foundation;

namespace Loomora.WinUI.Prototype;

internal static class OutlineHandlesSelfTest
{
    // The outline of the checks: 100 px wide, 50 px high, its top left corner at the origin.
    private static readonly (double Left, double Top, double Right, double Bottom) Box = (0, 0, 100, 50);

    private const double MinSide = 10;

    internal static void Run(List<string> failures)
    {
        CheckFreeResize(failures);
        CheckResizeKeepingRatio(failures);
        CheckAreaOffset(failures);
    }

    // Free: each grabbed edge follows the pointer and the opposite edge stays. A side never goes below the minimum.
    private static void CheckFreeResize(List<string> failures)
    {
        var right = new OutlineHandles.Grab(false, true, false, false);
        Expect(failures, Same(OutlineHandles.Resized(Box, right, new Point(150, 20), keepRatio: false, MinSide), (0, 0, 150, 50)),
            "the right edge follows the pointer and the height stays");
        var topLeft = new OutlineHandles.Grab(true, false, true, false);
        Expect(failures, Same(OutlineHandles.Resized(Box, topLeft, new Point(20, 10), keepRatio: false, MinSide), (20, 10, 100, 50)),
            "a corner moves its two edges and keeps the opposite corner");
        var left = new OutlineHandles.Grab(true, false, false, false);
        Expect(failures, Same(OutlineHandles.Resized(Box, left, new Point(400, 20), keepRatio: false, MinSide), (90, 0, 100, 50)),
            "a left edge dragged past the right edge stops at the minimum width");
        var bottom = new OutlineHandles.Grab(false, false, false, true);
        Expect(failures, Same(OutlineHandles.Resized(Box, bottom, new Point(70, -30), keepRatio: false, MinSide), (0, 0, 100, 10)),
            "a bottom edge dragged above the top edge stops at the minimum height");
    }

    // Keeping the ratio: the scale is the pointer's distance from the anchor along the grabbed direction. A corner keeps the
    // opposite corner, an edge the middle of the opposite edge. The shorter side never goes below the minimum.
    private static void CheckResizeKeepingRatio(List<string> failures)
    {
        var right = new OutlineHandles.Grab(false, true, false, false);
        Expect(failures, Same(OutlineHandles.Resized(Box, right, new Point(200, 0), keepRatio: true, MinSide), (0, -25, 200, 75)),
            "the right edge doubles the outline around the middle of its height");
        var bottomRight = new OutlineHandles.Grab(false, true, false, true);
        Expect(failures, Same(OutlineHandles.Resized(Box, bottomRight, new Point(200, 100), keepRatio: true, MinSide), (0, 0, 200, 100)),
            "the bottom right corner doubles the outline and keeps the top left corner");
        Expect(failures, Same(OutlineHandles.Resized(Box, bottomRight, new Point(0, 0), keepRatio: true, MinSide), (0, 0, 20, 10)),
            "a corner dragged onto the opposite corner stops at the minimum of the shorter side");
    }

    // The offset of a resized area: the scaled area, translated by it, has its box at the new bounds.
    private static void CheckAreaOffset(List<string> failures)
    {
        // A rectangle 100 x 50 mm centered on its origin, doubled in width with its left edge kept at -50 mm.
        Expect(failures, Same(JobStage.AreaOffsetAfter((-50, -25), (2, 1), (-50, -25)), (50, 0)),
            "an area doubled in width from its left edge moves its origin right by half the growth");
        // The same rectangle at the offset (10, 5), its box from (-40, -20) to (60, 30), halved from its top right corner: its bottom
        // left corner moves to (10, 5), and the top right corner stays at (60, 30).
        Expect(failures, Same(JobStage.AreaOffsetAfter((-50, -25), (0.5, 0.5), (10, 5)), (35, 17.5)),
            "an area halved from its top right corner keeps that corner");
    }

    private static bool Same((double Left, double Top, double Right, double Bottom) actual,
                             (double Left, double Top, double Right, double Bottom) expected) =>
        Near(actual.Left, expected.Left) && Near(actual.Top, expected.Top) && Near(actual.Right, expected.Right)
        && Near(actual.Bottom, expected.Bottom);

    private static bool Same((double X, double Y) actual, (double X, double Y) expected) =>
        Near(actual.X, expected.X) && Near(actual.Y, expected.Y);

    private static bool Near(double actual, double expected) => Math.Abs(actual - expected) < 1e-9;

    private static void Expect(List<string> failures, bool condition, string what)
    {
        if (!condition)
            failures.Add("outline handles, " + what);
    }
}
