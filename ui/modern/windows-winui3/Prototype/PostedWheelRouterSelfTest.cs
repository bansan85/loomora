// The checks of PostedWheelRouter.ScrollTarget: the offset after a wheel turn, kept within the scroll range. Called by
// Settings.SelfTest. Each failing check is added to the list as a sentence.
using System.Collections.Generic;

namespace Loomora.WinUI.Prototype;

internal static class PostedWheelRouterSelfTest
{
    internal static void Run(List<string> failures)
    {
        Expect(failures, PostedWheelRouter.ScrollTarget(100, 500, 120, false) == 52, "a turn pushed away scrolls up one notch");
        Expect(failures, PostedWheelRouter.ScrollTarget(100, 500, -120, false) == 148, "a turn pulled in scrolls down one notch");
        Expect(failures, PostedWheelRouter.ScrollTarget(100, 500, 120, true) == 148, "a turn to the right scrolls right one notch");
        Expect(failures, PostedWheelRouter.ScrollTarget(10, 500, 120, false) == 0, "a scroll stops at the top");
        Expect(failures, PostedWheelRouter.ScrollTarget(490, 500, -120, false) == 500, "a scroll stops at the bottom");
        Expect(failures, PostedWheelRouter.ScrollTarget(100, 500, 30, false) == 88, "a quarter notch scrolls a quarter notch");
    }

    private static void Expect(List<string> failures, bool condition, string what)
    {
        if (!condition)
            failures.Add("posted wheel router, " + what);
    }
}
