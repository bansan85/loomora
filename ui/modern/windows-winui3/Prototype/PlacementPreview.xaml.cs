// The large preview of the Compute nails page: the picture, the outline of the support and the nails of the layout.
using System;
using System.Collections.Generic;
using Loomora.WinUI.Session;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Media;
using Windows.Foundation;

namespace Loomora.WinUI.Prototype;

public sealed partial class PlacementPreview : UserControl
{
    private const double Side = 320;

    public PlacementPreview()
    {
        InitializeComponent();
        Stage.Clip = new RectangleGeometry { Rect = new Rect(0, 0, Side, Side) };
    }

    // Draws what is given: any of the three may be missing (no picture, no support or no nails).
    internal void Show(ImageSource? picture, FrameInfo? support, IReadOnlyList<(double X, double Y)>? nails)
    {
        if (support == null)
        {
            Picture.Visibility = Visibility.Collapsed;
            OutlineShape.Points = new PointCollection();
            NailDots.Data = null;
            return;
        }

        (double width, double height) = LayoutDrawing.SizeOf(support);
        double scale = LayoutDrawing.Scale(support, Side - 8);
        double boxWidth = width * scale;
        double boxHeight = height * scale;
        if (picture == null)
        {
            Picture.Visibility = Visibility.Collapsed;
        }
        else
        {
            Picture.Source = picture;
            Picture.Width = boxWidth;
            Picture.Height = boxHeight;
            Canvas.SetLeft(Picture, (Side - boxWidth) / 2);
            Canvas.SetTop(Picture, (Side - boxHeight) / 2);
            Picture.Visibility = Visibility.Visible;
        }
        OutlineShape.Points = LayoutDrawing.OutlinePoints(support, Side - 8, 4);
        NailDots.Data = nails == null ? null : LayoutDrawing.Dots(support, nails, Side - 8, 1.6, 4);
    }
}
