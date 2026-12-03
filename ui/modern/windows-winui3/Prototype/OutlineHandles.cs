using System;
using Microsoft.UI.Input;
using Microsoft.UI.Xaml.Media;
using Windows.Foundation;

namespace Loomora.WinUI.Prototype;

// The eight handles of a rectangular outline on a stage (a corner or the middle of an edge): where a press grabs one, the squares
// that draw them, and the resize cursor over each. Shared by the stages that scale an outline by hand (the picture of the
// Composition tab in JobStage, the shape of a layout in LayoutStage). A bounds value is (Left, Top, Right, Bottom) in the
// stage's pixels, y down. Pure functions: nothing here keeps state. Thread affinity: the UI thread.
internal static class OutlineHandles
{
    // The distance from a handle where a press grabs it, in px.
    internal const double GripPx = 10;

    // The drawn handle: a square of twice this half side (8 px).
    internal const double GripHalfPx = 4;

    // The edges a press grabbed: a corner grabs two (one horizontal and one vertical), the middle of an edge one, no handle none.
    internal readonly record struct Grab(bool Left, bool Right, bool Top, bool Bottom)
    {
        internal bool Any => Left || Right || Top || Bottom;
    }

    // The handles the point is on, within GripPx. Only the eight handles count: a point along an edge between them is not a handle.
    internal static Grab At((double Left, double Top, double Right, double Bottom) bounds, Point p)
    {
        double middleX = (bounds.Left + bounds.Right) / 2;
        double middleY = (bounds.Top + bounds.Bottom) / 2;
        bool Near(double x, double y) => Math.Abs(p.X - x) <= GripPx && Math.Abs(p.Y - y) <= GripPx;
        return new Grab(
            Left: Near(bounds.Left, bounds.Top) || Near(bounds.Left, middleY) || Near(bounds.Left, bounds.Bottom),
            Right: Near(bounds.Right, bounds.Top) || Near(bounds.Right, middleY) || Near(bounds.Right, bounds.Bottom),
            Top: Near(bounds.Left, bounds.Top) || Near(middleX, bounds.Top) || Near(bounds.Right, bounds.Top),
            Bottom: Near(bounds.Left, bounds.Bottom) || Near(middleX, bounds.Bottom) || Near(bounds.Right, bounds.Bottom));
    }

    // The squares of the eight handles: on each corner and on the middle of each edge of the bounds.
    internal static Geometry Grips((double Left, double Top, double Right, double Bottom) bounds)
    {
        double middleX = (bounds.Left + bounds.Right) / 2;
        double middleY = (bounds.Top + bounds.Bottom) / 2;
        Point[] centres =
        {
            new Point(bounds.Left, bounds.Top), new Point(middleX, bounds.Top), new Point(bounds.Right, bounds.Top),
            new Point(bounds.Left, middleY), new Point(bounds.Right, middleY),
            new Point(bounds.Left, bounds.Bottom), new Point(middleX, bounds.Bottom), new Point(bounds.Right, bounds.Bottom),
        };
        var group = new GeometryGroup();
        foreach (Point c in centres)
            group.Children.Add(new RectangleGeometry
            {
                Rect = new Rect(c.X - GripHalfPx, c.Y - GripHalfPx, 2 * GripHalfPx, 2 * GripHalfPx),
            });
        return group;
    }

    // The resize cursor over the grabbed handle, or null when no handle is grabbed.
    internal static InputSystemCursorShape? Cursor(Grab grab)
    {
        if ((grab.Left && grab.Top) || (grab.Right && grab.Bottom))
            return InputSystemCursorShape.SizeNorthwestSoutheast;
        if ((grab.Right && grab.Top) || (grab.Left && grab.Bottom))
            return InputSystemCursorShape.SizeNortheastSouthwest;
        if (grab.Left || grab.Right)
            return InputSystemCursorShape.SizeWestEast;
        if (grab.Top || grab.Bottom)
            return InputSystemCursorShape.SizeNorthSouth;
        return null;
    }
}
