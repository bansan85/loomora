// The checks of the one mm to pixel mapping of the stage (StageMapping) that need no UI: the screen moves up for a positive y, a
// drag up raises the layout, a layout offset of -20 mm moves the nails 20 mm down, and the arrow keys raise the offset on Up.
// Called by Settings.SelfTest. Each failing check is added to the list as a sentence.
using System;
using System.Collections.Generic;

namespace Loomora.WinUI.Prototype;

internal static class StageMappingSelfTest
{
    // The centre of the stage in px, and the scale in px per mm.
    private const double CentreX = 300;
    private const double CentreY = 200;
    private const double Scale = 2;

    internal static void Run(List<string> failures)
    {
        CheckPositiveYIsUp(failures);
        CheckRoundTrip(failures);
        CheckDragUp(failures);
        CheckOffsetMinus20IsDown(failures);
        CheckArrowKeys(failures);
    }

    // A positive y is above the centre (a smaller pixel y), a negative one below it.
    private static void CheckPositiveYIsUp(List<string> failures)
    {
        Expect(failures, Near(StageMapping.PixelY(CentreY, 20, Scale), 160), "a y of +20 mm must be drawn 40 px above the centre");
        Expect(failures, Near(StageMapping.PixelY(CentreY, -20, Scale), 240), "a y of -20 mm must be drawn 40 px below the centre");
    }

    // The mm of a pixel are the inverse of the pixel of a mm.
    private static void CheckRoundTrip(List<string> failures)
    {
        double x = StageMapping.MmX(CentreX, StageMapping.PixelX(CentreX, 12.5, Scale), Scale);
        double y = StageMapping.MmY(CentreY, StageMapping.PixelY(CentreY, -7.25, Scale), Scale);
        Expect(failures, Near(x, 12.5) && Near(y, -7.25), "the mm of a pixel must give back the mm it was drawn from");
    }

    // A drag up by 10 px (a smaller pixel y) raises the point by 5 mm at 2 px per mm.
    private static void CheckDragUp(List<string> failures)
    {
        double before = StageMapping.MmY(CentreY, 200, Scale);
        double after = StageMapping.MmY(CentreY, 190, Scale);
        Expect(failures, Near(after - before, 5), "a drag up must raise the layout: y grows as the pointer goes up");
    }

    // The layout offset of -20 mm is drawn 20 mm below the centre, as the nails are moved by its translation.
    private static void CheckOffsetMinus20IsDown(List<string> failures)
    {
        double translation = StageMapping.PixelY(0, -20, 1);
        Expect(failures, Near(translation, 20), "a layout offset of y = -20 mm must move the layout 20 mm down");
    }

    // Up raises the offset by the step, Down lowers it, Right raises x, and ten steps of 0.1 mm end at 1 mm.
    private static void CheckArrowKeys(List<string> failures)
    {
        (double X, double Y) up = JobStage.NudgedOffset((0, 0), 0, -1, 0.1);
        (double X, double Y) down = JobStage.NudgedOffset((0, 0), 0, 1, 1);
        (double X, double Y) right = JobStage.NudgedOffset((0, 0), 1, 0, 0.1);
        Expect(failures, Near(up.Y, 0.1), "the Up arrow must raise the layout: its offset y grows by the step");
        Expect(failures, Near(down.Y, -1), "the Down arrow must lower the layout: its offset y falls by the step");
        Expect(failures, Near(right.X, 0.1), "the Right arrow must move the layout to the right");
        (double X, double Y) offset = (0, 0);
        for (int i = 0; i < 10; i++)
            offset = JobStage.NudgedOffset(offset, 0, -1, 0.1);
        Expect(failures, Near(offset.Y, 1), "ten Up steps of 0.1 mm must end at 1 mm, without drift");
    }

    private static bool Near(double read, double expected) => Math.Abs(read - expected) < 1e-9;

    private static void Expect(List<string> failures, bool condition, string what)
    {
        if (!condition)
            failures.Add("stage mapping, " + what);
    }
}
