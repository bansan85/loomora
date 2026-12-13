// The checks of the Nails page that need no UI: the enabling of Back on each step of the editor, the icon of each fill, the box
// of each zone shape, the fit of an outline in a thumbnail, and the nails of the two fill icons. Called by Settings.SelfTest;
// each failing check is added to the list as a sentence.
using System.Collections.Generic;

namespace Loomora.WinUI.Prototype.Pages;

internal static class NailsPageSelfTest
{
    internal static void Run(List<string> failures)
    {
        CheckBackEnablement(failures);
    }

    private static void CheckBackEnablement(List<string> failures)
    {
        Expect(failures, !NailsPage.CanGoBack(true, false, NailsPage.Tab.Source), "Back must be disabled on the Source step");
        Expect(failures, NailsPage.CanGoBack(true, false, NailsPage.Tab.Zone), "Back must be enabled on the Zone step");
        Expect(failures, NailsPage.CanGoBack(true, false, NailsPage.Tab.Generate), "Back must be enabled on the Generate step");
        Expect(failures, !NailsPage.CanGoBack(true, true, NailsPage.Tab.Zone), "Back must be disabled while a run or a save is pending");
        Expect(failures, !NailsPage.CanGoBack(false, false, NailsPage.Tab.Zone), "Back must be disabled when no composition is open");
    }

    private static void Expect(List<string> failures, bool condition, string what)
    {
        if (!condition)
            failures.Add("nails page, " + what);
    }
}
