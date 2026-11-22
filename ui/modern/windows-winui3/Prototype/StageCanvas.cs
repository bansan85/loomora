using Microsoft.UI.Input;
using Microsoft.UI.Xaml.Controls;

namespace Loomora.WinUI.Prototype;

// A canvas that exposes its cursor: UIElement.ProtectedCursor is reachable only from a derived class.
public sealed class StageCanvas : Canvas
{
    public InputCursor? StageCursor
    {
        get => ProtectedCursor;
        set => ProtectedCursor = value;
    }
}
