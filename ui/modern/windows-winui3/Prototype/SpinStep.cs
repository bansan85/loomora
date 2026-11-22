// Spin steps of a NumberBox in decimal arithmetic. The spin buttons add the step as a single-precision number:
// 1 + (float)0.1 gives 1.100000001490116. A spin step is therefore redone in decimal (1.1 + 0.1 = 1.2); a typed
// value is kept as it is.
using System;
using Microsoft.UI.Xaml.Controls;

namespace Loomora.WinUI.Prototype;

internal sealed class SpinStep
{
    private readonly decimal _step;

    // The last value of the box, as the page knows it (set in code, or after a spin step).
    private double _last;

    public SpinStep(decimal step, double value)
    {
        _step = step;
        _last = value;
    }

    // Remembers a value the page sets in code: the next change is compared with it.
    public void Set(double value)
    {
        _last = value;
    }

    // Call from ValueChanged. A change of one step (up or down) is redone in decimal and written back into the box.
    public void Changed(NumberBox box)
    {
        double value = box.Value;
        if (double.IsNaN(value))
            return;

        double step = (float)_step;
        double delta = value - _last;
        if (Math.Abs(Math.Abs(delta) - step) < 1e-12)
        {
            decimal next = (decimal)_last + (delta > 0 ? _step : -_step);
            _last = (double)next;
            // Setting the value here does not raise ValueChanged again.
            box.Value = _last;
            return;
        }
        _last = value;
    }
}
