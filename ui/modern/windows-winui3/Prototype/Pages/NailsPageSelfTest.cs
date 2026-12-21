// The checks of the Nails page that need no UI: the enabling of Back on each step of the editor, the icon of each fill, the box
// and the default parameters of each nailing area shape, the fit of an outline in a thumbnail, the nails of the two fill icons, the default name of a composition, the tabs of the editor, the keys of the Nailing area dropdown,
// the image of a new composition, and the threshold of the image. Called by Settings.SelfTest. Each failing check is added to the list as a sentence.
using System;
using System.Collections.Generic;
using System.Linq;
using Loomora.WinUI.Session;
using Windows.Foundation;

namespace Loomora.WinUI.Prototype.Pages;

internal static class NailsPageSelfTest
{
    internal static void Run(List<string> failures)
    {
        CheckBackEnablement(failures);
        CheckFillText(failures);
        CheckFit(failures);
        CheckShapeBoxes(failures);
        CheckDefaultSpecs(failures);
        CheckFillIcons(failures);
        CheckIconNails(failures);
        CheckStageOrientation(failures);
        CheckDefaultName(failures);
        CheckTabs(failures);
        CheckNailingAreaBoxKeys(failures);
        CheckSoleImageId(failures);
        CheckThreshold(failures);
    }

    // The threshold is off (null) while its check is off, whatever the slider shows. While the check is on, it is the slider
    // value rounded to a whole number (Math.Round rounds a half to the even neighbour: 127.5 gives 128).
    private static void CheckThreshold(List<string> failures)
    {
        Expect(failures, NailsPage.ThresholdOf(true, 128) == 128, "an enabled threshold at 128 must be 128");
        Expect(failures, NailsPage.ThresholdOf(true, 127.5) == 128, "an enabled threshold at 127.5 must round to 128");
        Expect(failures, NailsPage.ThresholdOf(true, 0) == 0, "an enabled threshold at the bottom of the slider must be 0");
        Expect(failures, NailsPage.ThresholdOf(true, 255) == 255, "an enabled threshold at the top of the slider must be 255");
        Expect(failures, NailsPage.ThresholdOf(false, 128) == null, "a disabled threshold must be off whatever the slider");
        Expect(failures, NailsPage.ThresholdOf(false, 0) == null, "a disabled threshold must be off at 0");
        Expect(failures, NailsPage.ThresholdOf(false, 255) == null, "a disabled threshold must be off at 255");
    }

    // A new composition takes the first "Composition <n>" that no composition of the project has, so a free number is reused.
    private static void CheckDefaultName(List<string> failures)
    {
        Expect(failures, NailsPage.DefaultCompositionName(Array.Empty<string>()) == "Composition 1",
            "a new composition in an empty project must be named Composition 1");
        Expect(failures, NailsPage.DefaultCompositionName(new[] { "Composition 1" }) == "Composition 2",
            "a new composition must skip the name Composition 1 when it is taken");
        Expect(failures, NailsPage.DefaultCompositionName(new[] { "Composition 2" }) == "Composition 1",
            "a new composition must reuse the free name Composition 1");
        Expect(failures, NailsPage.DefaultCompositionName(new[] { "Composition 1", "Composition 2", "Nailing area 1" }) == "Composition 3",
            "a new composition must take the first free number after the taken ones");
    }

    // The tip of a heart (the point lowest on the support picker) is drawn below the centre on the picker, in a layout thumbnail
    // and on the Nails stage. The core is y down. The stage takes y up (its nails are in the placement frame) and draws
    // y as centre - y * scale, so the stage outline is the negated one.
    private static void CheckStageOrientation(List<string> failures)
    {
        double[] heart = SupportStore.Resolve(new ShapeSpec("Heart", 200, 200, new ShapeDetails()), null, out _) ?? Array.Empty<double>();
        int tip = 0;
        for (int i = 0; i + 1 < heart.Length; i += 2)
        {
            if (heart[i + 1] > heart[2 * tip + 1])
                tip = i / 2;
        }
        double lowest = heart[2 * tip + 1];
        Expect(failures, lowest > 0, "the tip of the heart must lie below the centre in the core (y down)");
        Expect(failures, Near(LayoutDrawing.PolylinePoints(heart, 1, 0)[tip].Y, lowest),
               "a layout thumbnail must draw the heart tip where the picker does");
        SupportOutlineMm stage = CompositionStage.StagePointsOf(heart);
        Expect(failures, Near(0 - stage.Points[tip].Y, lowest), "the Nails stage must draw the heart tip where the picker does");
        Expect(failures, Near(stage.Points[tip].Y, -lowest), "the Nails stage outline must be the core outline with y negated");
    }

    // The icon of each fill, in the order of PlacementIcons: Outline 0, Edge 1, Density 2, Grid 3, Motif 4, Grid following the contours 5.
    private static void CheckFillIcons(List<string> failures)
    {
        Expect(failures, NailsPage.IconIndexOf("outline") == 0, "the Outline fill must use icon 0");
        Expect(failures, NailsPage.IconIndexOf("edge") == 1, "the Edge fill must use icon 1");
        Expect(failures, NailsPage.IconIndexOf("density") == 2, "the Density fill must use icon 2");
        Expect(failures, NailsPage.IconIndexOf("grid") == 3, "the Grid fill must use icon 3");
        Expect(failures, NailsPage.IconIndexOf("motif") == 4, "the Motif fill must use icon 4");
        Expect(failures, NailsPage.IconIndexOf("mesh") == 5, "the Grid following the contours fill must use icon 5");
    }

    // Every icon draws nails, and the two icons added for the motif and the contour grid keep their nails inside the black shape
    // (centre 18, 18 px, radius 11 px in the 36 px icon). The two icons differ.
    private static void CheckIconNails(List<string> failures)
    {
        for (int placement = 0; placement < 6; placement++)
            Expect(failures, PlacementIcons.NailPoints(placement).Count > 0, "placement icon " + placement + " must draw nails");
        Expect(failures, PlacementIcons.NailPoints(4).All(InsideShape), "the motif icon must keep its nails inside the shape");
        Expect(failures, PlacementIcons.NailPoints(5).All(InsideShape), "the contour icon must keep its nails inside the shape");
        Expect(failures, !PlacementIcons.NailPoints(4).SequenceEqual(PlacementIcons.NailPoints(5)), "the motif and contour icons must differ");
    }

    private static bool InsideShape(Point point) => Math.Sqrt(Math.Pow(point.X - 18, 2) + Math.Pow(point.Y - 18, 2)) <= 11;

    // A shape thumbnail takes the nailing area defaults: 200 by 150 mm, and a 200 mm square for the circle and the square.
    private static void CheckShapeBoxes(List<string> failures)
    {
        Expect(failures, NailsPage.ShapeBoxOf("circle") == (200, 200), "a circle must be drawn in a 200 mm square");
        Expect(failures, NailsPage.ShapeBoxOf("square") == (200, 200), "a square must be drawn in a 200 mm square");
        Expect(failures, NailsPage.ShapeBoxOf("rectangle") == (200, 150), "a rectangle must be drawn in 200 by 150 mm");
        Expect(failures, NailsPage.ShapeBoxOf("ellipse") == (200, 150), "an ellipse must be drawn in 200 by 150 mm");
    }

    // A new nailing area starts on the box of its shape and on the default details of the support picker, as a new support does.
    private static void CheckDefaultSpecs(List<string> failures)
    {
        Expect(failures, NailsPage.DefaultSpecOf("circle") == new ShapeSpec("Circle", 200, 200, new ShapeDetails()),
            "a new circle nailing area must start with a 200 mm diameter and the default details");
        Expect(failures, NailsPage.DefaultSpecOf("drop") == new ShapeSpec("Drop", 200, 150, new ShapeDetails()),
            "a new drop nailing area must start in a 200 by 150 mm box with the default exponent m");
        Expect(failures, NailsPage.DefaultSpecOf("clover") == new ShapeSpec("Clover", 200, 150, new ShapeDetails()),
            "a new clover nailing area must start with the default number of petals");
    }

    // A 200 by 150 mm outline in a 40 px square with a 2 px margin: 36 by 27 px (the proportions kept), centred on both axes.
    private static void CheckFit(List<string> failures)
    {
        var rectangle = new (double X, double Y)[] { (-100, -75), (100, -75), (100, 75), (-100, 75) };
        List<Point> fitted = NailsPage.FitPoints(rectangle, 40, 2);
        Expect(failures, fitted.Count == 4, "the fit must keep every point of the outline");
        Expect(failures, Near(fitted[0].X, 2) && Near(fitted[0].Y, 6.5), "the fit must place the top left corner at (2, 6.5)");
        Expect(failures, Near(fitted[2].X, 38) && Near(fitted[2].Y, 33.5), "the fit must place the bottom right corner at (38, 33.5)");
        Expect(failures, Near(fitted[2].X - fitted[0].X, 36) && Near(fitted[2].Y - fitted[0].Y, 27),
               "the fit must draw a 200 by 150 outline as 36 by 27 px");
    }

    private static bool Near(double read, double expected) => Math.Abs(read - expected) < 1e-9;

    // A disabled fill shows its reason in parentheses after its name, without the full stop; an allowed fill shows its name alone.
    private static void CheckFillText(List<string> failures)
    {
        Expect(failures, NailsPage.FillShownText("Edge", new Loomora.WinUI.Session.FillAvailability("edge", true, string.Empty, true)) == "Edge",
            "an allowed fill shows its name alone");
        Expect(failures, NailsPage.FillShownText("Edge", new Loomora.WinUI.Session.FillAvailability("edge", false, "needs solid shapes.", true))
            == "Edge (needs solid shapes)", "a disabled fill shows its reason in parentheses");
    }

    private static void CheckBackEnablement(List<string> failures)
    {
        Expect(failures, !NailsPage.CanGoBack(true, true, NailsPage.Tab.NailingArea), "Back must be disabled while a run or a save is pending");
        Expect(failures, !NailsPage.CanGoBack(false, false, NailsPage.Tab.NailingArea), "Back must be disabled when no composition is open");
    }

    // The tabs of the editor are Source, Image and Nailing area, in this order. Back is off on Source and on for the two other tabs.
    private static void CheckTabs(List<string> failures)
    {
        NailsPage.Tab[] tabs = Enum.GetValues<NailsPage.Tab>();
        Expect(failures, tabs.SequenceEqual(new[] { NailsPage.Tab.Source, NailsPage.Tab.Image, NailsPage.Tab.NailingArea }),
               "the tabs of the editor must be Source, Image and Nailing area, in this order");
        Expect(failures, tabs[^1] == NailsPage.Tab.NailingArea, "no tab must come after Nailing area");
        Expect(failures, !NailsPage.CanGoBack(true, false, NailsPage.Tab.Source), "Back must be disabled on the Source tab");
        Expect(failures, NailsPage.CanGoBack(true, false, NailsPage.Tab.Image), "Back must be enabled on the Image tab");
        Expect(failures, NailsPage.CanGoBack(true, false, NailsPage.Tab.NailingArea), "Back must be enabled on the Nailing area tab");
    }

    // The Nailing area dropdown lists New nailing area, then every stored nailing area of the support (no nailing area depends on the image content, so none is
    // left out), then the separator, then the eleven shapes. The separator is neither a nailing area nor a shape.
    private static void CheckNailingAreaBoxKeys(List<string> failures)
    {
        List<object> keys = NailsPage.NailingAreaBoxKeys(new[] { 7, 9 }).ToList();
        Expect(failures, keys.Count == 1 + 2 + 1 + NailsSession.NailingAreaShapes.Length,
               "the Nailing area dropdown must list New nailing area, the two nailing areas, the separator and the eleven shapes");
        Expect(failures, Equals(keys[0], NailsPage.NewNailingAreaKey), "New nailing area must come first in the Nailing area dropdown");
        Expect(failures, Equals(keys[1], 7) && Equals(keys[2], 9), "the stored nailing areas must follow New nailing area in their order");
        Expect(failures, Equals(keys[3], NailsPage.SeparatorKey), "the separator must come after the nailing areas and before the shapes");
        Expect(failures, keys.Skip(4).SequenceEqual(NailsSession.NailingAreaShapes),
               "the shapes must follow the separator in the order of the picker");
        List<object> noNailingArea = NailsPage.NailingAreaBoxKeys(Array.Empty<int>()).ToList();
        Expect(failures, Equals(noNailingArea[1], NailsPage.SeparatorKey), "a support with no nailing area must show the separator right after New nailing area");
    }

    // A new composition starts with the image of the project when the project has exactly one: with no image when it has none or several.
    private static void CheckSoleImageId(List<string> failures)
    {
        var photo = new ImageItem(7, "Photo", "PNG");
        var scan = new ImageItem(9, "Scan", "PNG");
        Expect(failures, NailsPage.SoleImageId(new[] { photo }) == 7, "a new composition must start with the image of a project that has one image");
        Expect(failures, NailsPage.SoleImageId(Array.Empty<ImageItem>()) == null, "a new composition must start with no image when the project has none");
        Expect(failures, NailsPage.SoleImageId(new[] { photo, scan }) == null, "a new composition must start with no image when the project has two images");
    }

    private static void Expect(List<string> failures, bool condition, string what)
    {
        if (!condition)
            failures.Add("nails page, " + what);
    }
}
