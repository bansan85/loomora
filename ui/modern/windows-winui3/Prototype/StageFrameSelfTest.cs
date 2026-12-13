// The checks of the frame a stage draws in (StageView.IsVisible) that need no UI: a shape is drawn when any part of it lies inside
// the frame, and a shape that only touches an edge, or lies beside the frame, is not drawn. Called by Settings.SelfTest. Each
// failing check is added to the list as a sentence.
using System.Collections.Generic;
using Windows.Foundation;

namespace Loomora.WinUI.Prototype;

internal static class StageFrameSelfTest
{
    internal static void Run(List<string> failures)
    {
        CheckVisibility(failures);
    }

    // The frame of a stage: the area inside the rulers, at the left and the top of the stage.
    private static void CheckVisibility(List<string> failures)
    {
        var frame = new Rect(40, 22, 100, 100);
        Expect(failures, StageView.IsVisible(new Rect(60, 40, 10, 10), frame), "a shape inside the frame is drawn");
        Expect(failures, StageView.IsVisible(new Rect(20, 10, 40, 40), frame), "a shape across a corner of the frame is drawn");
        Expect(failures, StageView.IsVisible(new Rect(-500, 40, 1000, 10), frame), "a shape larger than the frame is drawn");
        Expect(failures, !StageView.IsVisible(new Rect(150, 40, 10, 10), frame), "a shape right of the frame is not drawn");
        Expect(failures, !StageView.IsVisible(new Rect(0, 40, 40, 10), frame), "a shape touching the left edge is not drawn");
        Expect(failures, !StageView.IsVisible(new Rect(40, 130, 10, 10), frame), "a shape below the frame is not drawn");
        Expect(failures, !StageView.IsVisible(new Rect(0, 0, 10, 10), frame), "a shape over the rulers is not drawn");
    }

    private static void Expect(List<string> failures, bool condition, string what)
    {
        if (!condition)
            failures.Add("stage frame, " + what);
    }
}
