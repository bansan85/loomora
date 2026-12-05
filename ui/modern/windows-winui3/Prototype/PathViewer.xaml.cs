// The popup of the path drawing at its computation size (Compute path, a click on the drawing). It is shown over the whole window
// by ShellWindow, at 90 % of its width and height, centred. The drawing is shown at one pixel per canvas pixel (the screen's
// device pixels); moving the pointer towards an edge of the popup pans the drawing that way, faster the nearer the edge.
using System;
using System.Diagnostics;
using System.Threading.Tasks;
using Microsoft.UI.Dispatching;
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
    // The pan starts when the pointer is past this fraction of the half size from the centre, and reaches MaxSpeed at the edge.
    private const double PanStart = 0.6;
    // Device-independent pixels per second at the edge.
    private const double MaxSpeed = 1200;

    private readonly DispatcherQueueTimer _timer;
    private readonly Stopwatch _clock = new Stopwatch();
    private Func<Task>? _download;
    private Point _pointer;
    private bool _pointerInside;
    private bool _centreWhenSized;

    public PathViewer()
    {
        InitializeComponent();
        _timer = DispatcherQueue.GetForCurrentThread().CreateTimer();
        _timer.Interval = TimeSpan.FromMilliseconds(16);
        _timer.Tick += Pan_Tick;
        Unloaded += (sender, e) => _timer.Stop();
    }

    // Shows the drawing (PNG) over the window. The download button calls `download`, which saves the drawing.
    internal void Show(byte[] png, Func<Task> download)
    {
        _download = download;
        _centreWhenSized = true;
        Picture.Source = PngSource.FromPng(png);
        Visibility = Visibility.Visible;
        CloseButton.Focus(FocusState.Programmatic);
    }

    // Hides the viewer and frees the drawing.
    internal void Hide()
    {
        _timer.Stop();
        _pointerInside = false;
        Visibility = Visibility.Collapsed;
        Picture.Source = null;
        _download = null;
    }

    // The speed of the pan along one axis, in px per second, for the pointer at `offset` from the centre of the viewport, half is
    // half the viewport's size on that axis. Zero up to PanStart, then rising with the square of how far past it the pointer is.
    internal static double Speed(double offset, double half)
    {
        double n = offset / half;
        double t = Math.Min(1.0, (Math.Abs(n) - PanStart) / (1.0 - PanStart));
        if (t <= 0)
            return 0;
        return Math.Sign(n) * t * t * MaxSpeed;
    }

    private void Picture_ImageOpened(object sender, RoutedEventArgs e)
    {
        if (Picture.Source is not BitmapImage bitmap)
            return;
        // One drawing pixel is one canvas pixel: its size in device pixels is the canvas size (RasterizationScale turns px into DIPs).
        double scale = XamlRoot?.RasterizationScale ?? 1.0;
        Picture.Width = bitmap.PixelWidth / scale;
        Picture.Height = bitmap.PixelHeight / scale;
        AutomationProperties.SetName(Picture, "Path drawing at computation size, " + bitmap.PixelWidth + " x " + bitmap.PixelHeight + " px");
    }

    private void Picture_ImageFailed(object sender, ExceptionRoutedEventArgs e)
    {
        ShellWindow.Current?.Notify("The drawing at computation size could not be shown: " + e.ErrorMessage);
        Hide();
    }

    // The drawing is centred once its size is laid out: the scroll offsets depend on the extent of the picture.
    private void Picture_SizeChanged(object sender, SizeChangedEventArgs e)
    {
        if (!_centreWhenSized || Scroller.ExtentWidth <= 0)
            return;
        _centreWhenSized = false;
        Scroller.ChangeView(Math.Max(0, (Scroller.ExtentWidth - Scroller.ViewportWidth) / 2),
                            Math.Max(0, (Scroller.ExtentHeight - Scroller.ViewportHeight) / 2), null, true);
    }

    private void Scroller_PointerEntered(object sender, PointerRoutedEventArgs e)
    {
        _pointerInside = true;
        _pointer = e.GetCurrentPoint(Scroller).Position;
        _clock.Restart();
        _timer.Start();
    }

    private void Scroller_PointerMoved(object sender, PointerRoutedEventArgs e) =>
        _pointer = e.GetCurrentPoint(Scroller).Position;

    private void Scroller_PointerExited(object sender, PointerRoutedEventArgs e)
    {
        _pointerInside = false;
        _timer.Stop();
    }

    // Moves the drawing by the pan of the pointer's position over the elapsed time. Nothing moves while the pointer is in the middle.
    private void Pan_Tick(DispatcherQueueTimer sender, object args)
    {
        double width = Scroller.ActualWidth;
        double height = Scroller.ActualHeight;
        double seconds = _clock.Elapsed.TotalSeconds;
        _clock.Restart();
        if (!_pointerInside || width <= 0 || height <= 0)
            return;
        double dx = Speed(_pointer.X - width / 2, width / 2) * seconds;
        double dy = Speed(_pointer.Y - height / 2, height / 2) * seconds;
        if (dx == 0 && dy == 0)
            return;
        Scroller.ChangeView(Scroller.HorizontalOffset + dx, Scroller.VerticalOffset + dy, null, true);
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
