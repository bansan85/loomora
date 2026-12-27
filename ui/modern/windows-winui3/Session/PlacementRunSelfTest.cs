// The checks of the answer of a placement run that need no project: the report of an ordinary run, the report of an accepted motif
// (its dropped nails count as requested), the reason of a motif that the core refused, the outcome that each answer gives, the count
// text of a run for the anchored preview and the fixed nail sets, and the text of the error codes a run can give (a code never shows
// as a bare number).
// Called by Settings.SelfTest. Each failing check is added to the list as a sentence.
using System.Collections.Generic;
using System.Linq;

namespace Loomora.WinUI.Session;

internal static class PlacementRunSelfTest
{
    private const string OrdinaryAnswer = "{\"requested\":10,\"placed\":7,\"reason\":\"min_distance\"}";

    private const string MotifOkAnswer = "{\"status\":\"ok\",\"nail_count\":7,\"dropped_lines\":2,\"dropped_min_distance\":3," +
                                         "\"refused_strings\":0,\"motif\":{\"pattern\":\"hatching\",\"hatching\":{\"angle_deg\":0,\"step_mm\":10}}}";

    private const string MotifOkNoDrop = "{\"status\":\"ok\",\"nail_count\":7,\"dropped_lines\":0,\"dropped_min_distance\":0," +
                                         "\"refused_strings\":0,\"motif\":{\"pattern\":\"hatching\",\"hatching\":{\"angle_deg\":0,\"step_mm\":10}}}";

    private const string MotifReason = "hatching.step_mm (5 mm) is below the layout minimum distance (10 mm)";

    private const string MotifRefused = "{\"status\":\"refused\",\"code\":\"cell_below_min_distance\",\"reason\":\"" + MotifReason + "\"}";

    internal static void Run(List<string> failures)
    {
        CheckOrdinaryReport(failures);
        CheckMotifReport(failures);
        CheckMotifRefusal(failures);
        CheckOutcomes(failures);
        CheckCountText(failures);
        CheckErrorTexts(failures);
    }

    // An ordinary run answers the nails requested, the nails placed and the reason of the shortfall.
    private static void CheckOrdinaryReport(List<string> failures)
    {
        Expect(failures, PlacementRunBackend.ParseReport(OrdinaryAnswer) is { Requested: 10, Placed: 7, Reason: "min_distance" },
               "an ordinary run must report the nails requested, the nails placed and the reason of the shortfall");
        Expect(failures, PlacementRunBackend.ParseReport(null) == null && PlacementRunBackend.ParseReport("not json") == null,
               "an answer that is no JSON object must give no report");
    }

    // An accepted motif answers its nail count. The nails it dropped at the outline (dropped_min_distance) were requested too, so they
    // count as requested, and the reason is the minimum distance. With none dropped, every nail is placed.
    private static void CheckMotifReport(List<string> failures)
    {
        Expect(failures, PlacementRunBackend.ParseReport(MotifOkAnswer) is { Requested: 10, Placed: 7, Reason: "min_distance" },
               "a motif run that dropped 3 nails at the outline must report 7 of 10 nails, for the minimum distance");
        Expect(failures, PlacementRunBackend.ParseReport(MotifOkNoDrop) is { Requested: 7, Placed: 7, Reason: "none" },
               "a motif run that dropped no nail must report every nail placed");
    }

    // A refused motif gives no report. Its reason is the text to show.
    private static void CheckMotifRefusal(List<string> failures)
    {
        Expect(failures, PlacementRunBackend.ParseReport(MotifRefused) == null, "a refused motif must give no report");
        Expect(failures, PlacementRunBackend.ParseRefusal(MotifRefused) == MotifReason,
               "a refused motif must give the reason the core wrote");
        Expect(failures, PlacementRunBackend.ParseRefusal(MotifOkNoDrop) == null && PlacementRunBackend.ParseRefusal(OrdinaryAnswer) == null,
               "an answer that is not a refusal must give no reason");
    }

    // The outcome of each answer: a report with its nails succeeds, a refused motif fails with the code of a rule refused and its reason
    // (not an internal error), and an answer of neither kind is an internal error.
    private static void CheckOutcomes(List<string> failures)
    {
        using NailSet nails = NailSet.Empty();
        Expect(failures, PlacementRunBackend.OutcomeOf(MotifOkNoDrop, nails).Succeeded,
               "a motif run with its report and its nails must succeed");
        PlacementRunOutcome refused = PlacementRunBackend.OutcomeOf(MotifRefused, null);
        Expect(failures, !refused.Succeeded && refused.Code == Native.ErrInvalidItem && refused.Reason == MotifReason,
               "a refused motif must fail with the code of a rule refused and its reason, not with an internal error");
        Expect(failures, FixedNailsSession.RunRefusal(refused) == MotifReason,
               "a refused motif must show its reason as the text of the run");
        Expect(failures, PlacementRunBackend.OutcomeOf("garbage", null).Code == Native.ErrInternal,
               "an answer of neither kind must be an internal error");
    }

    // The count text of a run, as the anchored preview and the fixed nail sets show it: every nail created reads N of N, a shortfall
    // gives its reason, and a side left out of the triangulation adds its sentence. The name of the run is not in the text.
    private static void CheckCountText(List<string> failures)
    {
        Expect(failures, new PlacementReport(10, 7, "min_distance").CountText()
                         == "7 of 10 nails created: some nails would have been closer than the minimum distance.",
               "a run that places 7 of 10 nails must read 7 of 10 nails created, with the reason of the shortfall");
        Expect(failures, new PlacementReport(7, 7, "none").CountText() == "7 of 7 nails created.",
               "a run that places every nail must read N of N nails created, with no reason");
        Expect(failures, new PlacementReport(7, 7, "none", 1).CountText()
                         == "7 of 7 nails created. 1 side of the shape was left out of the triangulation: it touches another side or lies within 0.001 mm of it.",
               "a run that places every nail but leaves out one side of the shape must add the sentence of that side");
    }

    // The error codes of the core and of the session have a text, and the text never shows the number of the code. The codes are the ones
    // of core/include/loomora.h and the session's own refusals (ProjectSession.ErrRefused and the file codes).
    private static void CheckErrorTexts(List<string> failures)
    {
        Expect(failures, ProjectSession.CodeText(Native.ErrInternal) == "An unexpected internal error occurred.",
               "the internal error must show its text, not its number");
        Expect(failures, ProjectSession.CodeText(Native.ErrInvalid) == "The input is not valid.",
               "the invalid input error must show its text, not its number");
        int[] named =
        {
            -1, -2, -3, -4,                                   // TOO_LONG, CAPACITY, INVALID, INTERNAL
            -10, -11, -12, -13, -14, -15, -16, -17, -18, -19, // IO to CANCELLED
            -20, -21, -22, -23,                               // HAS_DEPENDENTS, INVALID_ITEM, TOO_LARGE_FOR_PLATFORM, AMBIGUOUS
            ProjectSession.ErrRefused, ProjectSession.ErrFileNotFound, ProjectSession.ErrFolderNotFound, ProjectSession.ErrFileInUse,
        };
        foreach (int code in named)
        {
            string text = ProjectSession.CodeText(code);
            Expect(failures, text.Length > 0 && !text.Any(char.IsDigit),
                   "the error code " + code + " must show a text with no number in it");
        }
    }

    private static void Expect(List<string> failures, bool condition, string what)
    {
        if (!condition)
            failures.Add(what);
    }
}
