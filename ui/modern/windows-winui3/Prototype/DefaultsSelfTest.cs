// The checks of the defaults of a new support and a new spool that need no UI: a new support is white, a new spool is black,
// 0.3 mm thick, 1000 m long and 0.4 opaque, and the values are the ones the pages accept (FieldRules) and write (SpoolItems.NewJson, in
// millimetres). Called by Settings.SelfTest. Each failing check is added to the list as a sentence.
using System.Collections.Generic;
using System.Text.Json.Nodes;
using Loomora.WinUI.Session;

namespace Loomora.WinUI.Prototype;

internal static class DefaultsSelfTest
{
    internal static void Run(List<string> failures)
    {
        CheckSupportColour(failures);
        CheckSpoolDefaults(failures);
        CheckSpoolUnits(failures);
    }

    // A new support is white, in the lower case form the file stores.
    private static void CheckSupportColour(List<string> failures)
    {
        Expect(failures, SupportStore.DefaultBackground == "#ffffff", "a new support must be white (#ffffff)");
    }

    // A new spool is black, 0.3 mm thick, 1000 m long and 0.4 opaque, and the Spools page takes each value.
    private static void CheckSpoolDefaults(List<string> failures)
    {
        Expect(failures, SpoolItems.NewColour == "#000000", "a new spool must be black (#000000)");
        Expect(failures, SpoolItems.NewDiameterMm == 0.3, "a new spool must be 0.3 mm thick");
        Expect(failures, SpoolItems.NewLengthMetres == 1000, "a new spool must be 1000 m long");
        Expect(failures, SpoolItems.NewOpacity == 0.4, "a new spool must have an opacity of 0.4");
        Expect(failures, FieldRules.Opacity.Problem(SpoolItems.NewOpacity) == null, "the default opacity must be taken");
        Expect(failures, FieldRules.SpoolDiameter.Problem(SpoolItems.NewDiameterMm) == null, "the default diameter must be taken");
        Expect(failures, FieldRules.SpoolLength.Problem(SpoolItems.NewLengthMetres) == null, "the default length must be taken");
    }

    // The length is typed in metres and stored in millimetres: 1000 m is 1000000 mm in the JSON of the new spool.
    private static void CheckSpoolUnits(List<string> failures)
    {
        JsonNode? item = JsonNode.Parse(SpoolItems.NewJson("Black", SpoolItems.NewColour, 1, SpoolItems.NewDiameterMm,
            SpoolItems.NewLengthMetres * SpoolItems.MillimetresPerMetre));
        Expect(failures, item?["color"]?.GetValue<string>() == "#000000", "the new spool JSON must hold the colour black");
        Expect(failures, item?["diameter_mm"]?.GetValue<double>() == 0.3, "the new spool JSON must hold 0.3 mm");
        Expect(failures, item?["available_length_mm"]?.GetValue<double>() == 1000000, "the new spool JSON must hold 1000000 mm");
    }

    private static void Expect(List<string> failures, bool condition, string what)
    {
        if (!condition)
            failures.Add("defaults, " + what);
    }
}
