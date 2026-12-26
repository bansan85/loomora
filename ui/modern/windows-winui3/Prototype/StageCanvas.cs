using System;
using Microsoft.UI.Input;
using Microsoft.UI.Xaml.Controls;
using Windows.Foundation;

namespace Loomora.WinUI.Prototype;

// A canvas that exposes its cursor: UIElement.ProtectedCursor is reachable only from a derived class.
public sealed class StageCanvas : Canvas
{
    public InputCursor? StageCursor
    {
        get => ProtectedCursor;
        set => ProtectedCursor = value;
    }

    // Takes a wheel turn that a program posted (120 for one notch) at a point of the canvas. True when used.
    // Called by PostedWheelRouter.
    internal Func<int, Point, bool>? WheelTurned { get; set; }
}
