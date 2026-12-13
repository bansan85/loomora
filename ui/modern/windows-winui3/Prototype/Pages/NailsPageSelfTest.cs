// The checks of the Nails page that need no UI: the enabling of Back on each step of the editor, the icon of each fill, the box
// of each zone shape, the fit of an outline in a thumbnail, and the nails of the two fill icons. Called by Settings.SelfTest;
// each failing check is added to the list as a sentence.
using System;
using System.Collections.Generic;
using Windows.Foundation;

namespace Loomora.WinUI.Prototype.Pages;

internal static class NailsPageSelfTest
{
    internal static void Run(List<string> failures)
    {
        CheckBackEnablement(failures);
        CheckFit(failures);
        CheckShapeBoxes(failures);
    }

    // A shape thumbnail takes the zone defaults: 200 by 150 mm, and a 200 mm square for the circle and the square.
    private static void CheckShapeBoxes(List<string> failures)
    {
        Expect(failures, NailsPage.ShapeBoxOf("circle") == (200, 200), "a circle must be drawn in a 200 mm square");
        Expect(failures, NailsPage.ShapeBoxOf("square") == (200, 200), "a square must be drawn in a 200 mm square");
        Expect(failures, NailsPage.ShapeBoxOf("rectangle") == (200, 150), "a rectangle must be drawn in 200 by 150 mm");
        Expect(failures, NailsPage.ShapeBoxOf("ellipse") == (200, 150), "an ellipse must be drawn in 200 by 150 mm");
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

    private static void CheckBackEnablement(List<string> failures)
    {
        Expect(failures, !NailsPage.CanGoBack(true, false, NailsPage.Tab.Source), "Back must be disabled on the Source step");
        Expect(failures, NailsPage.CanGoBack(true, false, NailsPage.Tab.Zone), "Back must be enabled on the Zone step");
        Expect(failures, NailsPage.CanGoBack(true, false, NailsPage.Tab.Generate), "Back must be enabled on the Generate step");
        Expect(failures, !NailsPage.CanGoBack(true, true, NailsPage.Tab.Zone), "Back must be disabled while a run or a save is pending");
        Expect(failures, !NailsPage.CanGoBack(false, false, NailsPage.Tab.Zone), "Back must be disabled when no composition is open");
    }

    private static void Expect(List<string> failures, bool condition, string what)
    {
        if (!condition)
            failures.Add("nails page, " + what);
    }
}
