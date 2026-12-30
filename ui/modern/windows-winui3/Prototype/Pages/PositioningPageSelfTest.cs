// The checks of the Positioning page that need no window: the page listens to the project only between its Loaded and Unloaded
// events. Called by Settings.SelfTest. Each failing check is added to the list as a sentence.
using System.Collections.Generic;
using Microsoft.UI.Xaml;

namespace Loomora.WinUI.Prototype.Pages;

internal static class PositioningPageSelfTest
{
    internal static void Run(List<string> failures)
    {
        CheckListensToProjectWhileLoaded(failures);
    }

    // A page that is not loaded does not listen to the project, and an unloaded page stops listening at once.
    private static void CheckListensToProjectWhileLoaded(List<string> failures)
    {
        var page = new PositioningPage();
        Expect(failures, !page.IsListeningToProject, "a Positioning page that is not loaded must not listen to the project");
        page.PositioningPage_Loaded(page, new RoutedEventArgs());
        Expect(failures, page.IsListeningToProject, "a loaded Positioning page must listen to the project");
        page.PositioningPage_Unloaded(page, new RoutedEventArgs());
        Expect(failures, !page.IsListeningToProject, "an unloaded Positioning page must stop listening to the project");
    }

    private static void Expect(List<string> failures, bool condition, string what)
    {
        if (!condition)
            failures.Add("positioning, " + what);
    }
}
