// The popup of the path drawing at its computation size (Compute path, a click on the drawing). It is shown over the whole window
// by ShellWindow, at 90 % of its width and height, centered. The drawing is shown at one pixel per canvas pixel (the screen's
// device pixels). The position of the pointer in the popup gives the part of the drawing shown at its center: the middle of the
// popup shows the middle of the drawing, the left edge shows the left of it, and 75 % to the left shows the point at 75 % of the
// drawing's width, clamped so that the drawing does not leave the popup.
using System;
using System.Threading.Tasks;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Automation;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Input;
using Microsoft.UI.Xaml.Media.Imaging;
using Windows.Foundation;
using VirtualKey = Windows.System.VirtualKey;

namespace Loomora.WinUI.Prototype;

internal sealed partial class PathViewer : UserControl
{
    private Func<Task>? _download;
    private bool _centerWhenSized;

    public PathViewer()
    {
        InitializeComponent();
    }

    // Shows the drawing (PNG) over the window. The download button calls `download`, which saves the drawing.
    internal void Show(byte[] png, Func<Task> download)
    {
        _download = download;
        _centerWhenSized = true;
        ImageView.Source = PngSource.FromPng(png);
        Visibility = Visibility.Visible;
        CloseButton.Focus(FocusState.Programmatic);
    }

    // Hides the viewer and frees the drawing.
    internal void Hide()
    {
        Visibility = Visibility.Collapsed;
        ImageView.Source = null;
        _download = null;
    }

    // The scroll offset that puts the point at `fraction` of the drawing (of `extent` px) at the center of a viewport of `viewport` px,
    // held so that the drawing's edges stay in the viewport: zero at the start, the largest offset at the end.
    internal static double OffsetFor(double fraction, double extent, double viewport)
    {
        double largest = Math.Max(0, extent - viewport);
        return Math.Clamp(fraction * extent - viewport / 2, 0, largest);
    }

    private void ImageView_ImageOpened(object sender, RoutedEventArgs e)
    {
        if (ImageView.Source is not BitmapImage bitmap)
            return;
        // One drawing pixel is one canvas pixel: its size in device pixels is the canvas size (RasterizationScale turns px into DIPs).
        double scale = XamlRoot?.RasterizationScale ?? 1.0;
        ImageView.Width = bitmap.PixelWidth / scale;
        ImageView.Height = bitmap.PixelHeight / scale;
        AutomationProperties.SetName(ImageView, "Path drawing at computation size, " + bitmap.PixelWidth + " x " + bitmap.PixelHeight + " px");
    }

    private void ImageView_ImageFailed(object sender, ExceptionRoutedEventArgs e)
    {
        ShellWindow.Current?.Notify("The drawing at computation size could not be shown: " + e.ErrorMessage);
        Hide();
    }

    // The drawing is centered once its size is laid out: the scroll offsets depend on the extent of the image.
    private void ImageView_SizeChanged(object sender, SizeChangedEventArgs e)
    {
        if (!_centerWhenSized || Scroller.ExtentWidth <= 0)
            return;
        _centerWhenSized = false;
        Scroller.ChangeView(Math.Max(0, (Scroller.ExtentWidth - Scroller.ViewportWidth) / 2),
                            Math.Max(0, (Scroller.ExtentHeight - Scroller.ViewportHeight) / 2), null, true);
    }

    // The pointer's position across the popup chooses the part of the drawing at the center (OffsetFor), on each axis.
    private void Scroller_PointerMoved(object sender, PointerRoutedEventArgs e)
    {
        double width = Scroller.ViewportWidth;
        double height = Scroller.ViewportHeight;
        if (width <= 0 || height <= 0 || Scroller.ExtentWidth <= 0)
            return;
        Point pointer = e.GetCurrentPoint(Scroller).Position;
        Scroller.ChangeView(OffsetFor(pointer.X / width, Scroller.ExtentWidth, width),
                            OffsetFor(pointer.Y / height, Scroller.ExtentHeight, height), null, true);
    }

    private void Close_Click(object sender, RoutedEventArgs e) => Hide();

    private async void Download_Click(object sender, RoutedEventArgs e)
    {
        if (_download != null)
            await _download();
    }

    // A tap on the scrim, outside the panel, closes the viewer; a tap on the panel is taken by Panel_Tapped.
    private void Scrim_Tapped(object sender, TappedRoutedEventArgs e) => Hide();

    private void Panel_Tapped(object sender, TappedRoutedEventArgs e) => e.Handled = true;

    private void Root_KeyDown(object sender, KeyRoutedEventArgs e)
    {
        if (e.Key != VirtualKey.Escape || Visibility != Visibility.Visible)
            return;
        Hide();
        e.Handled = true;
    }
}
