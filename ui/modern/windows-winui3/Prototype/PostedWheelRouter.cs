using System;
using System.Collections.Generic;
using System.Linq;
using System.Runtime.InteropServices;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Controls.Primitives;
using Microsoft.UI.Xaml.Media;
using Windows.Foundation;
using Windows.Graphics;

namespace Loomora.WinUI.Prototype;

// Applies the wheel turns that PostedWheelFilter keeps out of WinUI: the drawing stage under the pointer zooms, or the ScrollViewer
// under the pointer scrolls. A turn with Ctrl (a pinch) scrolls nothing. Thread affinity: the UI thread, which owns the routers.
internal sealed unsafe class PostedWheelRouter
{
    // The scroll of one wheel notch, in DIPs: three lines of 16.
    private const double ScrollPerNotch = 48;
    // The delta of one wheel notch.
    private const double WheelNotch = 120;
    // Turns closer than this belong to one gesture: each one starts from the target of the last one, not from the animated offset.
    private const long GestureMs = 300;

    // The routers by window handle. Set by Attach, removed when the window closes.
    private static readonly Dictionary<nint, PostedWheelRouter> s_routers = new();

    private readonly Window _window;
    // The last scroll: its viewer, its axis, its target and its time (Environment.TickCount64).
    private ScrollViewer? _scroller;
    private bool _horizontal;
    private double _target;
    private long _scrolledMs;

    private PostedWheelRouter(Window window) => _window = window;

    // Applies the posted turns of `window` until it closes.
    internal static void Attach(Window window)
    {
        nint handle = WinRT.Interop.WindowNative.GetWindowHandle(window);
        s_routers[handle] = new PostedWheelRouter(window);
        window.Closed += (sender, args) => s_routers.Remove(handle);
        PostedWheelFilter.Turned = Route;
    }

    // Reads the pointer position now, then queues the turn on the dispatcher queue of its window. The window procedure does not call XAML.
    private static void Route(PostedWheelTurn turn)
    {
        if (!s_routers.TryGetValue(turn.Window, out PostedWheelRouter? router) || !TryCursor(out PointInt32 cursor))
            return;
        router._window.DispatcherQueue.TryEnqueue(() => router.Apply(turn, cursor));
    }

    // Applies a posted turn at the pointer position (screen pixels). On the way up from the element under the pointer, the first
    // stage that takes the turn zooms it, or the first ScrollViewer that scrolls on its axis.
    private void Apply(PostedWheelTurn turn, PointInt32 position)
    {
        if (_window.Content is not UIElement content || content.XamlRoot is not { } xamlRoot)
            return;
        Point point = xamlRoot.CoordinateConverter.ConvertScreenToLocal(position);
        for (DependencyObject? element = ElementAt(xamlRoot, content, point); element != null; element = VisualTreeHelper.GetParent(element))
        {
            if (element is StageCanvas { WheelTurned: { } zoom } stage && zoom(turn.Delta, content.TransformToVisual(stage).TransformPoint(point)))
                return;
            if (!turn.Control && element is ScrollViewer scroller && Scroll(scroller, turn))
                return;
        }
    }

    // The topmost element at `point` (DIPs): in the open popups first, then in the window. Null when there is none.
    private static UIElement? ElementAt(XamlRoot xamlRoot, UIElement content, Point point)
    {
        foreach (Popup popup in VisualTreeHelper.GetOpenPopupsForXamlRoot(xamlRoot))
        {
            if (popup.Child is { } child && TopmostAt(child, point) is { } hit)
                return hit;
        }
        return TopmostAt(content, point);
    }

    // The topmost element of `subtree` at `point` (DIPs). Null when there is none.
    private static UIElement? TopmostAt(UIElement subtree, Point point) =>
        VisualTreeHelper.FindElementsInHostCoordinates(point, subtree).FirstOrDefault();

    // Scrolls `scroller` by a turn. False when it does not scroll on the axis of the turn, or when the view does not accept the change.
    private bool Scroll(ScrollViewer scroller, PostedWheelTurn turn)
    {
        bool horizontal = turn.Horizontal;
        double extent = horizontal ? scroller.ScrollableWidth : scroller.ScrollableHeight;
        ScrollMode mode = horizontal ? scroller.HorizontalScrollMode : scroller.VerticalScrollMode;
        if (extent <= 0 || mode == ScrollMode.Disabled)
            return false;
        long now = Environment.TickCount64;
        bool gesture = ReferenceEquals(scroller, _scroller) && horizontal == _horizontal && now - _scrolledMs < GestureMs;
        double offset = horizontal ? scroller.HorizontalOffset : scroller.VerticalOffset;
        double target = ScrollTarget(gesture ? _target : offset, extent, turn.Delta, horizontal);
        if (!scroller.ChangeView(horizontal ? target : null, horizontal ? null : target, null))
            return false;
        _scroller = scroller;
        _horizontal = horizontal;
        _target = target;
        _scrolledMs = now;
        return true;
    }

    // The offset after a turn, within 0..extent. A turn pushed away scrolls up, a turn to the right scrolls right.
    internal static double ScrollTarget(double from, double extent, int delta, bool horizontal)
    {
        double notches = delta / WheelNotch;
        double change = horizontal ? notches : -notches;
        return Math.Clamp(from + change * ScrollPerNotch, 0, extent);
    }

    // The pointer position in screen pixels. False when it cannot be read.
    private static bool TryCursor(out PointInt32 position)
    {
        PointInt32 screen = default;
        bool read = GetCursorPos(&screen) != 0;
        position = screen;
        return read;
    }

    [DllImport("user32.dll")]
    private static extern int GetCursorPos(PointInt32* point);
}
