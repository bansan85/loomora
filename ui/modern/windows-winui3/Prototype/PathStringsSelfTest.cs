// The checks of the path strings of the stage (JobStage.PathStrings) that need no UI: a path with no string draws none, the
// layer shows the first lines of the path and stays within its count, and the core's segment record is 32 bytes (four doubles).
// Called by Settings.SelfTest. Each failing check is added to the list as a sentence.
using System.Collections.Generic;

namespace Loomora.WinUI.Prototype;

internal static class PathStringsSelfTest
{
    internal static void Run(List<string> failures)
    {
        CheckStringsDrawn(failures);
        CheckLinesShown(failures);
        CheckSegmentLayout(failures);
    }

    // A path with no string draws none, and a path with one string draws it.
    private static void CheckStringsDrawn(List<string> failures)
    {
        var none = new PathView(new List<(double Ax, double Ay, double Bx, double By)>(), null, null, 0, 1, null);
        var one = new PathView(new List<(double Ax, double Ay, double Bx, double By)> { (0, 0, 10, 10) }, null, null, 0, 1, null);
        Expect(failures, !JobStage.DrawsAnyString(null), "no path draws no string");
        Expect(failures, !JobStage.DrawsAnyString(none), "a path with no string draws none");
        Expect(failures, JobStage.DrawsAnyString(one), "a path with one string draws it");
    }

    // The layer shows the first lines of the path: all of them without a layer, none at 0, and a layer beyond the path all of them.
    private static void CheckLinesShown(List<string> failures)
    {
        Expect(failures, JobStage.LinesShown(null, 5) == 5, "without a layer every line is shown");
        Expect(failures, JobStage.LinesShown(3, 5) == 3, "a layer of 3 shows the first 3 lines");
        Expect(failures, JobStage.LinesShown(0, 5) == 0, "a layer of 0 shows no line");
        Expect(failures, JobStage.LinesShown(9, 5) == 5, "a layer beyond the path shows all of it");
        Expect(failures, JobStage.LinesShown(-2, 5) == 0, "a negative layer shows no line");
        Expect(failures, JobStage.LinesShown(null, 0) == 0, "a path with no line shows none");
    }

    // The core's segment record is four doubles: 32 bytes, as the segments read by PathJobSegments are laid out.
    private static void CheckSegmentLayout(List<string> failures)
    {
        Expect(failures, Native.PathSegmentSize == 32, "the segment record of the core must be 32 bytes (four doubles)");
    }

    private static void Expect(List<string> failures, bool condition, string what)
    {
        if (!condition)
            failures.Add("path strings, " + what);
    }
}
