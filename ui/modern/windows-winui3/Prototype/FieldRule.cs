// The rule of one number field: the values it takes, and the message of a value it refuses. The bounds are those of the
// backend, or the bounds the page states where the backend takes any value (see FieldRules).
using System;
using System.Globalization;

namespace Loomora.WinUI.Prototype;

// Minimum and Maximum are inclusive, unless OpenMinimum makes the minimum exclusive. An infinite bound is no bound. A field with
// no bound at all takes any finite number. Optional: an empty field (NaN) is taken, as "no value" is the field's default.
internal sealed record FieldRule(
    string Label,
    double Minimum = double.NegativeInfinity,
    double Maximum = double.PositiveInfinity,
    bool Whole = false,
    bool OpenMinimum = false,
    bool Optional = false)
{
    // The message for a value the field does not take, or null when it takes the value. The message names the field (Label)
    // and its bound. An empty field is "must be a number" unless the field is Optional.
    public string? Problem(double value)
    {
        if (double.IsNaN(value))
            return Optional ? null : Label + ": must be a number";
        if (double.IsInfinity(value))
            return Label + ": must be a number";
        if (Whole && value != Math.Floor(value))
            return Label + ": must be a whole number " + Range();
        bool tooLow = !double.IsNegativeInfinity(Minimum) && (OpenMinimum ? value <= Minimum : value < Minimum);
        bool tooHigh = !double.IsPositiveInfinity(Maximum) && value > Maximum;
        if (tooLow || tooHigh)
            return Label + ": must be " + Range();
        return null;
    }

    // The bound in words: "from 0 to 100", "above 0 and at most 100000", "at least 0.002" or "at most 50".
    private string Range()
    {
        bool hasMinimum = !double.IsNegativeInfinity(Minimum);
        bool hasMaximum = !double.IsPositiveInfinity(Maximum);
        if (hasMinimum && hasMaximum)
            return OpenMinimum
                ? "above " + Show(Minimum) + " and at most " + Show(Maximum)
                : "from " + Show(Minimum) + " to " + Show(Maximum);
        if (hasMinimum)
            return (OpenMinimum ? "above " : "at least ") + Show(Minimum);
        return "at most " + Show(Maximum);
    }

    // A bound or a value as the messages write it: at most nine decimals, no trailing zeros.
    internal static string Show(double value)
    {
        return value.ToString("0.#########", CultureInfo.InvariantCulture);
    }
}
