using System;
using Microsoft.UI.Input;
using Microsoft.UI.Xaml.Media;
using Windows.Foundation;

namespace Loomora.WinUI.Prototype;

// The eight handles of a rectangular outline on a stage (a corner or the middle of an edge): where a press grabs one, the squares
// that draw them, the resize cursor over each, and the bounds once a handle is dragged. Shared by the outlines that JobStage scales
// by hand: the image of the String tab and the nailing area of Fixed nails. A bounds value is (Left, Top, Right, Bottom) in the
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

    // The bounds once the grabbed handles are dragged to the point p. Free: each grabbed edge follows p and the opposite edge stays.
    // keepRatio: the bounds keep their ratio, and the scale is the distance of p from the anchor along the grabbed direction over the
    // distance of the grabbed point (a corner keeps the opposite corner, the middle of an edge keeps the middle of the opposite edge).
    // A side never goes below minSide (px), so the bounds never turn over. No handle grabbed: the bounds are unchanged.
    internal static (double Left, double Top, double Right, double Bottom) Resized(
        (double Left, double Top, double Right, double Bottom) bounds, Grab grab, Point p, bool keepRatio, double minSide)
    {
        if (keepRatio)
            return ResizedKeepingRatio(bounds, grab, p, minSide);
        (double left, double top, double right, double bottom) = bounds;
        if (grab.Left)
            left = Math.Min(p.X, right - minSide);
        else if (grab.Right)
            right = Math.Max(p.X, left + minSide);
        if (grab.Top)
            top = Math.Min(p.Y, bottom - minSide);
        else if (grab.Bottom)
            bottom = Math.Max(p.Y, top + minSide);
        return (left, top, right, bottom);
    }

    private static (double Left, double Top, double Right, double Bottom) ResizedKeepingRatio(
        (double Left, double Top, double Right, double Bottom) bounds, Grab grab, Point p, double minSide)
    {
        double middleX = (bounds.Left + bounds.Right) / 2;
        double middleY = (bounds.Top + bounds.Bottom) / 2;
        // The grabbed point and the anchor on each axis. An axis that is not grabbed uses the middle of the bounds.
        double grabX = grab.Left ? bounds.Left : grab.Right ? bounds.Right : middleX;
        double anchorX = grab.Left ? bounds.Right : grab.Right ? bounds.Left : middleX;
        double grabY = grab.Top ? bounds.Top : grab.Bottom ? bounds.Bottom : middleY;
        double anchorY = grab.Top ? bounds.Bottom : grab.Bottom ? bounds.Top : middleY;
        double dx = grabX - anchorX;
        double dy = grabY - anchorY;
        double length = dx * dx + dy * dy;
        double shorter = Math.Min(bounds.Right - bounds.Left, bounds.Bottom - bounds.Top);
        if (length <= 0 || shorter <= 0)
            return bounds;
        double scale = Math.Max(((p.X - anchorX) * dx + (p.Y - anchorY) * dy) / length, minSide / shorter);
        return (anchorX + (bounds.Left - anchorX) * scale, anchorY + (bounds.Top - anchorY) * scale,
                anchorX + (bounds.Right - anchorX) * scale, anchorY + (bounds.Bottom - anchorY) * scale);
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
