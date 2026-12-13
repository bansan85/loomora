// The checks of the options column of the Supports editor that need no UI: the width of the column is the one of App.xaml
// (SupportOptionsWidth), and two fields of a pair share a row from that width and not below it. Called by Settings.SelfTest.
// Each failing check is added to the list as a sentence.
using System.Collections.Generic;

namespace Loomora.WinUI.Prototype.Pages;

internal static class SupportsPageSelfTest
{
    internal static void Run(List<string> failures)
    {
        CheckOptionsWidth(failures);
    }

    // One width is both the breakpoint of the two-field rows and the widest the column grows to, so the rows share a field pair
    // exactly when the column is at its widest.
    private static void CheckOptionsWidth(List<string> failures)
    {
        Expect(failures, SupportsPage.OptionsWidth == 440, "the options column is 440 px wide at most (App.xaml SupportOptionsWidth)");
        Expect(failures, SupportsPage.SideBySideAt(440), "two fields share a row at 440 px");
        Expect(failures, !SupportsPage.SideBySideAt(439.5), "two fields are stacked below 440 px");
    }

    private static void Expect(List<string> failures, bool condition, string what)
    {
        if (!condition)
            failures.Add("supports editor, " + what);
    }
}
