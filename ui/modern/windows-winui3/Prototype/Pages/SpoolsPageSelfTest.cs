// The checks of the Spools page that need no window: the Diameter (mm) box steps by 0.1 mm, and a spin of that box keeps the
// decimal value (SpinStep). The page listens to the project only while it is loaded. Called by Settings.SelfTest. Each failing
// check is added to the list as a sentence.
using System.Collections.Generic;
using Microsoft.UI.Xaml;

namespace Loomora.WinUI.Prototype.Pages;

internal static class SpoolsPageSelfTest
{
    internal static void Run(List<string> failures)
    {
        CheckDiameterStep(failures);
        CheckListensToProjectWhileLoaded(failures);
    }

    // A spin up from 1 by 0.1 gives exactly 1.1: the box adds the step in single precision, and SpinStep redoes the sum in decimal.
    private static void CheckDiameterStep(List<string> failures)
    {
        var page = new SpoolsPage();
        if (page.FindName("DiameterBox") is not Microsoft.UI.Xaml.Controls.NumberBox box)
        {
            failures.Add("spools page, the Diameter (mm) box must exist on the page");
            return;
        }
        Expect(failures, XamlChecks.SameSingle(box.SmallChange, 0.1), "the Diameter (mm) box must step by 0.1 mm");
        box.Value = 1.0;
        box.Value = 1.0 + 0.1f;
        Expect(failures, box.Value == 1.1, "a spin up from 1 by 0.1 mm must give 1.1 in the Diameter (mm) box");
    }

    // A page that is not loaded does not listen to the project, and an unloaded page stops listening at once.
    private static void CheckListensToProjectWhileLoaded(List<string> failures)
    {
        var page = new SpoolsPage();
        Expect(failures, !page.IsListeningToProject, "a Spools page that is not loaded must not listen to the project");
        page.SpoolsPage_Loaded(page, new RoutedEventArgs());
        Expect(failures, page.IsListeningToProject, "a loaded Spools page must listen to the project");
        page.SpoolsPage_Unloaded(page, new RoutedEventArgs());
        Expect(failures, !page.IsListeningToProject, "an unloaded Spools page must stop listening to the project");
    }

    private static void Expect(List<string> failures, bool condition, string what)
    {
        if (!condition)
            failures.Add("spools page, " + what);
    }
}
