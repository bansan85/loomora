// The shapes of a nail layout as the composition stage draws them (JobStage.SetLayoutShapes). Positions are in mm from
// the centre of the support, X to the right and Y up (spec 002 FR-015). StageMapping draws them.
using System.Collections.Generic;

namespace Loomora.WinUI.Prototype;

// The one mapping of the stage and of the drawings of a support: millimetres from the centre of the support (X to the right,
// Y up) to pixels (X to the right, Y down), at `scale` px per mm around the pixel (centreX, centreY). Pure.
internal static class StageMapping
{
    // The pixel x of the mm x.
    internal static double PixelX(double centreX, double x, double scale) => centreX + x * scale;

    // The pixel y of the mm y: y grows upwards in mm and downwards in pixels.
    internal static double PixelY(double centreY, double y, double scale) => centreY - y * scale;

    // The mm x of the pixel x: the inverse of PixelX.
    internal static double MmX(double centreX, double pixelX, double scale) => (pixelX - centreX) / scale;

    // The mm y of the pixel y: the inverse of PixelY.
    internal static double MmY(double centreY, double pixelY, double scale) => (centreY - pixelY) / scale;
}

// The outline of the support: a closed polyline (the last point joins the first one).
public record SupportOutlineMm(IReadOnlyList<(double X, double Y)> Points)
{
    // Whether the point (x, y), in mm, lies inside the outline (even-odd rule). An outline of fewer than three points has no inside.
    public bool Contains(double x, double y)
    {
        if (Points.Count < 3)
            return false;
        bool inside = false;
        for (int i = 0, j = Points.Count - 1; i < Points.Count; j = i++)
        {
            (double xi, double yi) = Points[i];
            (double xj, double yj) = Points[j];
            if ((yi > y) != (yj > y) && x < (xj - xi) * (y - yi) / (yj - yi) + xi)
                inside = !inside;
        }
        return inside;
    }
}

// A nail of the layout: its number, its centre and its diameter, in mm.
public record LayoutNailMm(int Id, double X, double Y, double DiameterMm);
