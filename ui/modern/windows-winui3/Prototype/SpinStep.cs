// Spin steps of a NumberBox in decimal arithmetic. The spin buttons add the step as a single-precision number:
// 1 + (float)0.1 gives 1.100000001490116. A change of exactly one step, up or down, is redone in decimal (1.1 + 0.1 = 1.2),
// and a typed value is kept as it is.
using System;
using Microsoft.UI.Xaml.Controls;
using Windows.Foundation;

namespace Loomora.WinUI.Prototype;

// Precondition: the step is the SmallChange of the box, which the spin buttons add.
// Postcondition: after a spin step, the box holds the decimal sum of its value before the spin and the step. Any other
// change leaves the value as the box holds it.
internal sealed class SpinStep
{
    private readonly decimal _step;

    // The value of the box after its last change (NaN when it holds no number).
    private double _last;

    private SpinStep(decimal step, double value)
    {
        _step = step;
        _last = value;
    }

    // Attaches the rule to a box, with the handler of its changes. Call once, after InitializeComponent. The handler runs once
    // per value, after the correction, so it never sees the single-precision value of a spin. A handler set in the XAML runs
    // first, which is why the XAML of these boxes has no ValueChanged.
    public static void Attach(NumberBox box, decimal step, TypedEventHandler<NumberBox, NumberBoxValueChangedEventArgs> changed)
    {
        var spin = new SpinStep(step, box.Value);
        box.ValueChanged += (sender, args) =>
        {
            // The write of a corrected value raises ValueChanged again, and that change reaches the handler.
            if (!spin.Correct(sender))
                changed(sender, args);
        };
    }

    // The value of a change from last to value: the decimal sum when the change is exactly one step up or down, else value.
    // The box adds the step as a single-precision number, so the change is compared with that number.
    internal static double Corrected(double last, double value, decimal step)
    {
        double floatStep = (float)step;
        bool oneStep = Math.Abs(Math.Abs(value - last) - floatStep) < 1e-12;
        if (!oneStep)
            return value;
        decimal sum = (decimal)last + (value > last ? step : -step);
        return (double)sum;
    }

    // Writes the corrected value back when the change is one step. Returns true when it wrote the box.
    private bool Correct(NumberBox box)
    {
        double value = box.Value;
        double next = Corrected(_last, value, _step);
        _last = next;
        if (double.IsNaN(value) || next == value)
            return false;
        box.Value = next;
        return true;
    }
}
