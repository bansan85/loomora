// What the pictures of the project draw: a nail of a layout, and the size of a support. Both come from the project
// (Session/LayoutStore.cs, Session/NailSet.cs); nothing here is sample data.
using System;
using Loomora.WinUI.Session;

namespace Loomora.WinUI.Prototype;

// A nail of a layout as the nail picture draws it: its number and its position in mm from the top left corner of the
// support's box (the layout stores it from the centre of the support).
internal sealed record NailDot(uint Id, double X, double Y)
{
    // The size of the box of a support, in mm: its dimensions, else the extent of its outline, else 200 mm.
    public static (double Width, double Height) SizeOf(FrameInfo frame)
    {
        double width = frame.WidthMm;
        double height = frame.HeightMm;
        if (width <= 0 || height <= 0)
        {
            width = Extent(frame.Outline, 0);
            height = Extent(frame.Outline, 1);
        }
        return width > 0 && height > 0 ? (width, height) : (200, 200);
    }

    private static double Extent(double[] outline, int axis)
    {
        if (outline.Length < 2)
            return 0;
        double min = double.MaxValue;
        double max = double.MinValue;
        for (int i = axis; i < outline.Length; i += 2)
        {
            min = Math.Min(min, outline[i]);
            max = Math.Max(max, outline[i]);
        }
        return max - min;
    }
}

// The size of a support for the image editor of a job: its name and its box in mm.
internal sealed record SupportRow(string Name, double WidthMm, double HeightMm);
