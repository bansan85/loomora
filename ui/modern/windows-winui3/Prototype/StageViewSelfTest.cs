// The checks of the view of a stage (StageView) that need no UI: the same support keeps its zoom and its pan, and another
// support goes back to the default zoom with no pan. Called by Settings.SelfTest. Each failing check is added to the list as a
// sentence.
using System.Collections.Generic;
using Windows.Foundation;

namespace Loomora.WinUI.Prototype;

internal static class StageViewSelfTest
{
    internal static void Run(List<string> failures)
    {
        CheckSameSupportKeepsView(failures);
        CheckAnotherSupportGoesBack(failures);
    }

    // Zooming in on support 7 and showing support 7 again keeps the zoom of 2 and the pan that the zoom made.
    private static void CheckSameSupportKeepsView(List<string> failures)
    {
        var view = new StageView();
        view.ShowSupport(7);
        view.ZoomAt(new Point(50, 40), 2);
        double centerX = view.CenterX;
        view.ShowSupport(7);
        Expect(failures, view.Zoom == 2, "the same support must keep the zoom");
        Expect(failures, view.CenterX == centerX, "the same support must keep the pan");
    }

    // Showing support 8 after a zoom of 2 on support 7 goes back to the default zoom of 1, with no pan.
    private static void CheckAnotherSupportGoesBack(List<string> failures)
    {
        var view = new StageView();
        view.ShowSupport(7);
        view.ZoomAt(new Point(50, 40), 2);
        view.ShowSupport(8);
        Expect(failures, view.Zoom == 1, "another support must go back to the default zoom");
        Expect(failures, view.CenterX == 0, "another support must go back with no pan");
    }

    private static void Expect(List<string> failures, bool condition, string what)
    {
        if (!condition)
            failures.Add("stage view, " + what);
    }
}
