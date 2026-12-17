// The checks of the defaults of a new support and a new spool that need no UI: a new support is white, a new spool is black,
// 0.1 mm thick, 1000 m long and 0.1 opaque, and the values are the ones the pages accept (FieldRules) and write (SpoolItems.NewJson, in
// millimetres). The default number of lines of a job is checked too (CompositionStage.DefaultLineCount). Called by Settings.SelfTest.
// Each failing check is added to the list as a sentence.
using System.Collections.Generic;
using System.Text.Json.Nodes;
using Loomora.WinUI.Prototype.Pages;
using Loomora.WinUI.Session;

namespace Loomora.WinUI.Prototype;

internal static class DefaultsSelfTest
{
    internal static void Run(List<string> failures)
    {
        CheckSupportColour(failures);
        CheckSpoolDefaults(failures);
        CheckSpoolUnits(failures);
        CheckLineCount(failures);
    }

    // The lines a job takes by default: the spool length over the smaller side of the extent of its nails, rounded to the nearest
    // line (a half goes away from zero), at least 1 and at most the limit of the Number of lines field. Nothing is given when that
    // side is 0.
    private static void CheckLineCount(List<string> failures)
    {
        Expect(failures, CompositionStage.DefaultLineCount(1000, new List<LayoutNailMm>()) == null,
            "an empty support gives no default line count");
        Expect(failures, CompositionStage.DefaultLineCount(1000, new List<LayoutNailMm> { new LayoutNailMm(1, 5, 5, 1) }) == null,
            "a single nail gives no default line count");
        Expect(failures, CompositionStage.DefaultLineCount(1000, NailBox(0, 100)) == null,
            "a zero-width extent gives no default line count");
        Expect(failures, CompositionStage.DefaultLineCount(1000, NailBox(100, 0)) == null,
            "a zero-height extent gives no default line count");
        Expect(failures, CompositionStage.DefaultLineCount(1000, NailBox(200, 100)) == 10,
            "the default line count divides the length by the smaller side, here 1000 mm over 100 mm");
        Expect(failures, CompositionStage.DefaultLineCount(1000, NailBox(200, 100, -300, -200)) == 10,
            "the extent is the difference of the coordinates, not their position");
        Expect(failures, CompositionStage.DefaultLineCount(249, NailBox(200, 100)) == 2,
            "a default line count of 2.49 rounds down to 2");
        Expect(failures, CompositionStage.DefaultLineCount(250, NailBox(200, 100)) == 3,
            "a default line count of 2.5 rounds away from zero to 3");
        Expect(failures, CompositionStage.DefaultLineCount(10, NailBox(200, 100)) == 1,
            "a default line count below 1 is raised to 1");
        Expect(failures, CompositionStage.DefaultLineCount(1000000000, NailBox(200, 100)) == 100000,
            "a default line count above the Number of lines field is limited to 100000");
    }

    // Two nails at opposite corners of a box of width x height mm, its left and bottom edges at left and bottom.
    private static List<LayoutNailMm> NailBox(double width, double height, double left = 0, double bottom = 0) =>
        new List<LayoutNailMm>
        {
            new LayoutNailMm(1, left, bottom, 1),
            new LayoutNailMm(2, left + width, bottom + height, 1),
        };

    // A new support is white, in the lower case form the file stores.
    private static void CheckSupportColour(List<string> failures)
    {
        Expect(failures, SupportStore.DefaultBackground == "#ffffff", "a new support must be white (#ffffff)");
    }

    // A new spool is named Spool, is black, 0.1 mm thick, 1000 m long and 0.1 opaque, and the Spools page takes each value.
    private static void CheckSpoolDefaults(List<string> failures)
    {
        Expect(failures, SpoolItems.NewName == "Spool", "a new spool must be named Spool");
        Expect(failures, SpoolItems.NewColour == "#000000", "a new spool must be black (#000000)");
        Expect(failures, SpoolItems.NewDiameterMm == 0.1, "a new spool must be 0.1 mm thick");
        Expect(failures, SpoolItems.NewLengthMetres == 1000, "a new spool must be 1000 m long");
        Expect(failures, SpoolItems.NewOpacity == 0.1, "a new spool must have an opacity of 0.1");
        Expect(failures, FieldRules.Opacity.Problem(SpoolItems.NewOpacity) == null, "the default opacity must be taken");
        Expect(failures, FieldRules.SpoolDiameter.Problem(SpoolItems.NewDiameterMm) == null, "the default diameter must be taken");
        Expect(failures, FieldRules.SpoolLength.Problem(SpoolItems.NewLengthMetres) == null, "the default length must be taken");
    }

    // The length is typed in metres and stored in millimetres: 1000 m is 1000000 mm in the JSON of the new spool.
    private static void CheckSpoolUnits(List<string> failures)
    {
        JsonNode? item = JsonNode.Parse(SpoolItems.NewJson("Black", SpoolItems.NewColour, SpoolItems.NewOpacity,
            SpoolItems.NewDiameterMm, SpoolItems.NewLengthMetres * SpoolItems.MillimetresPerMetre));
        Expect(failures, item?["color"]?.GetValue<string>() == "#000000", "the new spool JSON must hold the colour black");
        Expect(failures, item?["opacity"]?.GetValue<double>() == 0.1, "the new spool JSON must hold an opacity of 0.1");
        Expect(failures, item?["diameter_mm"]?.GetValue<double>() == 0.1, "the new spool JSON must hold 0.1 mm");
        Expect(failures, item?["available_length_mm"]?.GetValue<double>() == 1000000, "the new spool JSON must hold 1000000 mm");
    }

    private static void Expect(List<string> failures, bool condition, string what)
    {
        if (!condition)
            failures.Add("defaults, " + what);
    }
}
