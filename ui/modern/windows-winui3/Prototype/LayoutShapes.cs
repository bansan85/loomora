// The shapes of a nail layout as the composition stage draws them (JobStage.SetLayoutShapes). Positions are in mm from
// the centre of the support, X to the right and Y down, as the stage draws them.
using System.Collections.Generic;

namespace Loomora.WinUI.Prototype;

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
