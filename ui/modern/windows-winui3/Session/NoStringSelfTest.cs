// The checks of the text of a run that drew no line (PathComputationSession.NoStringText) that need no UI: a high opacity is
// named as the cause, and a low or unknown opacity keeps the generic text. Called by Settings.SelfTest. Each failing check is
// added to the list as a sentence.
using System.Collections.Generic;

namespace Loomora.WinUI.Session;

internal static class NoStringSelfTest
{
    private const string Generic = "No string can be drawn with these nails and parameters";

    internal static void Run(List<string> failures)
    {
        Expect(failures, PathComputationSession.NoStringText(1).Contains("at opacity 1:", System.StringComparison.Ordinal),
            "an opacity of 1 must be named as the cause");
        Expect(failures, PathComputationSession.NoStringText(0.9).Contains("at opacity 0.9:", System.StringComparison.Ordinal),
            "an opacity of 0.9 must be named as the cause");
        Expect(failures, PathComputationSession.NoStringText(0.4) == Generic, "a low opacity must keep the generic text");
        Expect(failures, PathComputationSession.NoStringText(null) == Generic, "an unknown opacity must keep the generic text");
    }

    private static void Expect(List<string> failures, bool condition, string what)
    {
        if (!condition)
            failures.Add(what);
    }
}
