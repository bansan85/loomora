// The turns of the mouse wheel on the stage that are not applied yet. The turns that arrive before the next zoom are summed, so one
// zoom and one render apply them all. Pure: the caller reads the pending turn and applies it.
namespace Loomora.WinUI.Prototype;

internal sealed class PendingWheelZoom
{
    private int _delta;
    private (double X, double Y) _anchor;

    // Adds a turn of the wheel (120 for one notch) at the pixel `anchor` of the stage. A turn of 0 is nothing.
    internal void Add(int delta, (double X, double Y) anchor)
    {
        _delta += delta;
        _anchor = anchor;
    }

    // Takes the sum of the pending turns and the anchor of the last one, and clears them. Returns false when the sum is 0.
    internal bool Take(out int delta, out (double X, double Y) anchor)
    {
        delta = _delta;
        anchor = _anchor;
        _delta = 0;
        return delta != 0;
    }
}
