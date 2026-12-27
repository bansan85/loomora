// The checks of the String page that need no UI: the sub-tabs, the default name of a new String, the reason Start is
// disabled, the fixed nail set chosen when the support changes, the enabled state and the placeholder reason of the fixed
// nail set dropdown, the anchored sets of an image and the choice of a nail source, the support and the image a new String
// starts with, the anchored count text, the orientation of the String stage and the stored pan of the image. Called by
// Settings.SelfTest. Each failing check is added to the list as a sentence.
using System;
using System.Collections.Generic;
using System.Linq;
using Loomora.WinUI.Session;

namespace Loomora.WinUI.Prototype.Pages;

internal static class StringPageSelfTest
{
    private const string NameReason = "Enter a name for the String first.";
    private const string SupportReason = "Choose a support first.";
    private const string ImageReason = "Choose an image first.";
    private const string SpoolReason = "Choose a spool first.";
    private const string FixedNeededReason = "Choose a fixed nail set.";
    private const string AnchoredNeededReason = "Choose an anchored nail set.";
    private const string NoNailSourceReason = "The support has no fixed nail set, and the image has no anchored nail set.";
    private const string RefusedParameters = "The line count is out of range.";

    internal static void Run(List<string> failures)
    {
        CheckTabs(failures);
        CheckDefaultName(failures);
        CheckStartRefusal(failures);
        CheckFixedSetAfterSupportChange(failures);
        CheckFixedSetBoxEnabled(failures);
        CheckFixedSetReason(failures);
        CheckAnchoredSetsOfImage(failures);
        CheckNailChoice(failures);
        CheckAnchoredSetAfterImageChange(failures);
        CheckNailSourceRefusal(failures);
        CheckSoleSupportAndImage(failures);
        CheckAnchoredCountText(failures);
        CheckStageOrientation(failures);
        CheckPanUp(failures);
    }

    // The sub-tabs of the String editor are Data, Parameters and Run, in this order.
    private static void CheckTabs(List<string> failures)
    {
        StringPage.Tab[] tabs = Enum.GetValues<StringPage.Tab>();
        Expect(failures, tabs.SequenceEqual(new[] { StringPage.Tab.Data, StringPage.Tab.Parameters, StringPage.Tab.Run }),
               "the sub-tabs of the String editor must be Data, Parameters and Run, in this order");
    }

    // A new String takes the first "String <n>" that no String of the project has, so a free number is reused.
    private static void CheckDefaultName(List<string> failures)
    {
        Expect(failures, StringPage.DefaultStringName(Array.Empty<string>()) == "String 1",
            "a new String in an empty project must be named String 1");
        Expect(failures, StringPage.DefaultStringName(new[] { "String 1" }) == "String 2",
            "a new String must skip the name String 1 when it is taken");
        Expect(failures, StringPage.DefaultStringName(new[] { "String 2" }) == "String 1",
            "a new String must reuse the free name String 1");
        Expect(failures, StringPage.DefaultStringName(new[] { "String 1", "String 2", "String 4" }) == "String 3",
            "a new String must take the first free number after the taken ones");
    }

    // Start is refused with the reason of the first missing item, in the order name, support, image, spool, parameters and
    // nail source. A complete String has no reason.
    private static void CheckStartRefusal(List<string> failures)
    {
        var complete = new StringPage.StartState(Name: "Warp", HasSupport: true, HasImage: true, HasSpool: true,
            ParametersRefusal: null, NailSourceRefusal: null);
        Expect(failures, StringPage.StartRefusalOf(complete) == null, "a complete String must not be refused");
        Expect(failures, StringPage.StartRefusalOf(complete with { Name = string.Empty, HasSupport = false, HasImage = false,
            HasSpool = false, ParametersRefusal = RefusedParameters, NailSourceRefusal = AnchoredNeededReason }) == NameReason,
            "a String with no name must give the reason of the name first");
        Expect(failures, StringPage.StartRefusalOf(complete with { HasSupport = false, HasImage = false, HasSpool = false,
            ParametersRefusal = RefusedParameters, NailSourceRefusal = AnchoredNeededReason }) == SupportReason,
            "a String with no support must give the reason of the support before the image");
        Expect(failures, StringPage.StartRefusalOf(complete with { HasImage = false, HasSpool = false,
            ParametersRefusal = RefusedParameters, NailSourceRefusal = AnchoredNeededReason }) == ImageReason,
            "a String with no image must give the reason of the image before the spool");
        Expect(failures, StringPage.StartRefusalOf(complete with { HasSpool = false, ParametersRefusal = RefusedParameters,
            NailSourceRefusal = AnchoredNeededReason }) == SpoolReason,
            "a String with no spool must give the reason of the spool before the parameters");
        Expect(failures, StringPage.StartRefusalOf(complete with { ParametersRefusal = RefusedParameters,
            NailSourceRefusal = AnchoredNeededReason }) == RefusedParameters,
            "a String with refused parameters must give the refusal verbatim before the nail source");
        Expect(failures, StringPage.StartRefusalOf(complete with { NailSourceRefusal = AnchoredNeededReason }) == AnchoredNeededReason,
            "a String with no nail source must give the reason of the nail source");
    }

    // The anchored sets of an image: each set of the image, in the order of the project. A set of another image is not listed.
    private static void CheckAnchoredSetsOfImage(List<string> failures)
    {
        var sets = new[] { new AnchoredSet(3, "Edge", 7), new AnchoredSet(4, "Motif", 7), new AnchoredSet(5, "Edge", 9) };
        Expect(failures, StringPage.SetsOfImage(sets, 7).Select(set => set.Id).SequenceEqual(new uint[] { 3, 4 }),
            "a String of an image with two anchored sets must list both, in the order of the project");
        Expect(failures, StringPage.SetsOfImage(sets, 9).Select(set => set.Id).SequenceEqual(new uint[] { 5 }),
            "a String must not list the anchored set of another image");
        Expect(failures, StringPage.SetsOfImage(sets, 1).Count == 0, "an image with no anchored set must list none");
    }

    // Choosing an anchored set clears the fixed nail set, and choosing a fixed nail set clears the anchored set: the core
    // refuses a String with both.
    private static void CheckNailChoice(List<string> failures)
    {
        Expect(failures, StringPage.AfterAnchoredChoice(4) == new StringPage.NailChoice(null, 4),
            "choosing an anchored set must clear the fixed nail set");
        Expect(failures, StringPage.AfterLayoutChoice(2) == new StringPage.NailChoice(2, null),
            "choosing a fixed nail set must clear the anchored set");
    }

    // An image with exactly one anchored set selects it, as a support with exactly one fixed nail set does.
    private static void CheckAnchoredSetAfterImageChange(List<string> failures)
    {
        var edge = new AnchoredSet(3, "Edge", 7);
        var motif = new AnchoredSet(4, "Motif", 7);
        Expect(failures, StringPage.AnchoredSetAfterImageChange(Array.Empty<AnchoredSet>()) == null,
            "an image with no anchored set must leave the anchored set choice empty");
        Expect(failures, StringPage.AnchoredSetAfterImageChange(new[] { edge }) == 3,
            "an image with exactly one anchored set must select it");
        Expect(failures, StringPage.AnchoredSetAfterImageChange(new[] { edge, motif }) == null,
            "an image with several anchored sets must leave the choice empty, so the user picks one");
    }

    // The reason a String has no nail source: a fixed nail set when the support has fixed nails, else an anchored set of its image.
    private static void CheckNailSourceRefusal(List<string> failures)
    {
        Expect(failures, StringPage.NailSourceRefusalOf(supportFixed: true, chosen: true, imageHasSets: false) == null,
            "a support with fixed nails and a chosen fixed nail set must have a nail source");
        Expect(failures, StringPage.NailSourceRefusalOf(supportFixed: true, chosen: false, imageHasSets: true) == FixedNeededReason,
            "a support with fixed nails and no fixed nail set must give the reason of the fixed nail set");
        Expect(failures, StringPage.NailSourceRefusalOf(supportFixed: false, chosen: true, imageHasSets: true) == null,
            "a chosen anchored set must be a nail source");
        Expect(failures, StringPage.NailSourceRefusalOf(supportFixed: false, chosen: false, imageHasSets: true) == AnchoredNeededReason,
            "an image with anchored sets and no chosen set must give the reason of the anchored set");
        Expect(failures, StringPage.NailSourceRefusalOf(supportFixed: false, chosen: false, imageHasSets: false) == NoNailSourceReason,
            "an image with no anchored set and a support with no fixed nails must give the reason of the nail source");
    }

    // A support change clears the fixed nail set of the String. The new support selects its set when it has exactly one.
    private static void CheckFixedSetAfterSupportChange(List<string> failures)
    {
        Expect(failures, StringPage.FixedSetAfterSupportChange(Array.Empty<int>()) == null,
            "a support with no fixed nail set must leave the Fixed nail set choice empty");
        Expect(failures, StringPage.FixedSetAfterSupportChange(new[] { 7 }) == 7,
            "a support with exactly one fixed nail set must select it");
        Expect(failures, StringPage.FixedSetAfterSupportChange(new[] { 7, 9 }) == null,
            "a support with several fixed nail sets must leave the choice empty, so the user picks one");
    }

    // The fixed nail set dropdown stays enabled with no fixed nail set. The core refuses a String with a fixed set and an
    // anchored set, so the dropdown is off only while the image has anchored nails.
    private static void CheckFixedSetBoxEnabled(List<string> failures)
    {
        Expect(failures, StringPage.FixedSetBoxEnabled(imageAnchored: false),
            "the fixed nail set dropdown must stay enabled with no fixed nail set");
        Expect(failures, !StringPage.FixedSetBoxEnabled(imageAnchored: true),
            "the fixed nail set dropdown must be disabled with an image that has anchored nails");
    }

    // The placeholder of the fixed nail set dropdown gives its reason: the support has no set, or the image has anchored nails.
    // A dropdown that lists the sets of a support has no reason while the image has no anchored nails.
    private static void CheckFixedSetReason(List<string> failures)
    {
        Expect(failures, StringPage.FixedSetReasonOf(supportHasSets: false, imageAnchored: false) == StringPage.NoFixedSetReason,
            "the placeholder of the fixed nail set dropdown must give the reason when the support has no fixed nail set");
        Expect(failures, StringPage.FixedSetReasonOf(supportHasSets: true, imageAnchored: false) == null,
            "the fixed nail set dropdown must give no reason when the support has sets and the image has no anchored nails");
        Expect(failures, StringPage.FixedSetReasonOf(supportHasSets: true, imageAnchored: true) == StringPage.ImageAnchoredReason,
            "the placeholder of the fixed nail set dropdown must give the reason of the anchored nails of the image");
        Expect(failures, StringPage.FixedSetReasonOf(supportHasSets: false, imageAnchored: true) == StringPage.NoFixedSetReason,
            "an image with anchored nails and a support with no fixed nail set must give the reason of the support");
    }

    // A new String starts with the support or the image of the project when the project has exactly one of them.
    private static void CheckSoleSupportAndImage(List<string> failures)
    {
        var circle = new SupportItem(5, "Circle", false, new ShapeSpec("Circle", 200, 200, new ShapeDetails()), null,
            Array.Empty<ZoneItem>(), "{}", string.Empty, Array.Empty<double>());
        var square = new SupportItem(6, "Square", false, new ShapeSpec("Square", 200, 200, new ShapeDetails()), null,
            Array.Empty<ZoneItem>(), "{}", string.Empty, Array.Empty<double>());
        Expect(failures, StringPage.SoleSupportId(new[] { circle }) == 5,
            "a new String must start with the support of a project that has one support");
        Expect(failures, StringPage.SoleSupportId(Array.Empty<SupportItem>()) == null,
            "a new String must start with no support when the project has none");
        Expect(failures, StringPage.SoleSupportId(new[] { circle, square }) == null,
            "a new String must start with no support when the project has two");
        var photo = new ImageItem(7, "Photo", "PNG");
        var scan = new ImageItem(9, "Scan", "PNG");
        Expect(failures, StringPage.SoleImageId(new[] { photo }) == 7,
            "a new String must start with the image of a project that has one image");
        Expect(failures, StringPage.SoleImageId(Array.Empty<ImageItem>()) == null,
            "a new String must start with no image when the project has none");
        Expect(failures, StringPage.SoleImageId(new[] { photo, scan }) == null,
            "a new String must start with no image when the project has two images");
    }

    // The anchored count reads "Anchored nails placed: <n> of <max>", with the numbers as they are (no digit grouping).
    private static void CheckAnchoredCountText(List<string> failures)
    {
        Expect(failures, StringPage.AnchoredCountText(3, 10) == "Anchored nails placed: 3 of 10",
            "the anchored count must read Anchored nails placed: 3 of 10");
        Expect(failures, StringPage.AnchoredCountText(0, 500) == "Anchored nails placed: 0 of 500",
            "a count of 0 must read Anchored nails placed: 0 of 500");
        Expect(failures, StringPage.AnchoredCountText(100000, 100000) == "Anchored nails placed: 100000 of 100000",
            "the anchored count must not group the digits of a large count");
    }

    // The tip of a heart (the point lowest on the support picker) is drawn below the centre on the picker, in a layout thumbnail
    // and on the String stage. The core is y up, so the tip has the least y. The stage draws y as centre - y * scale, so the
    // stage outline is the core outline, and the thumbnail draws the tip where the stage does.
    private static void CheckStageOrientation(List<string> failures)
    {
        double[] heart = SupportStore.Resolve(new ShapeSpec("Heart", 200, 200, new ShapeDetails()), null, out _) ?? Array.Empty<double>();
        int tip = 0;
        for (int i = 0; i + 1 < heart.Length; i += 2)
        {
            if (heart[i + 1] < heart[2 * tip + 1])
                tip = i / 2;
        }
        double lowest = heart[2 * tip + 1];
        Expect(failures, lowest < 0, "the tip of the heart must lie below the centre in the core (y up)");
        Expect(failures, Near(LayoutDrawing.PolylinePoints(heart, 1, 0)[tip].Y, -lowest),
               "a layout thumbnail must draw the heart tip where the stage does");
        SupportOutlineMm stage = StringStage.StagePointsOf(heart);
        Expect(failures, Near(stage.Points[tip].Y, lowest), "the String stage outline must be the core outline");
        Expect(failures, Near(0 - stage.Points[tip].Y, -lowest), "the String stage must draw the heart tip below the centre");
    }

    // The image pan is stored with y up, as the mm position of the image is: a pan down on the stage (positive pixels) is a
    // negative y in the placement, and the way back gives the same pan.
    private static void CheckPanUp(List<string> failures)
    {
        var geometry = new StringGeometry(0, false, false, 100, 0, 0.1, 0.5, 0.5, 1, 1);
        StringPlacement placement = StringStage.PlacementOf(geometry, (100, 100), (100, 100));
        Expect(failures, Near(placement.Pan.Y, -0.1), "a pan down on the String stage must be stored with a negative y");
        StringGeometry back = StringStage.ToStage(new ImageGeometry(0, false, false), placement, (100, 100), (100, 100));
        Expect(failures, Near(back.PanY, 0.1), "the stored pan must come back to the String stage unchanged");
    }

    private static bool Near(double read, double expected) => Math.Abs(read - expected) < 1e-9;

    private static void Expect(List<string> failures, bool condition, string what)
    {
        if (!condition)
            failures.Add("string page, " + what);
    }
}
