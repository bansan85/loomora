// The bounds of the number fields of a support shape and of its exclusion zone, as the shape module takes them
// (core/src/shape/shape.cpp, loomora_shape.h), and the message of a value it refuses. The fields check a value with these
// rules before they take it; ShapeFieldRulesSelfTest checks the bounds against the module.
using System;
using System.Globalization;

namespace Loomora.WinUI.Prototype;

// A number field: the bounds it takes, inclusive, and whether it takes whole numbers only. Label is the name the messages
// give the field (the accessible name of the field).
internal sealed record FieldRule(string Label, double Minimum, double Maximum, bool Whole = false)
{
    // The message for a value the field does not take, or null when it takes the value. A NaN (an empty or unreadable
    // field) is not a number.
    public string? Problem(double value)
    {
        if (double.IsNaN(value))
            return Label + ": must be a number";
        string bounds = " from " + ShapeFieldRules.Show(Minimum) + " to " + ShapeFieldRules.Show(Maximum);
        if (Whole && value != Math.Floor(value))
            return Label + ": must be a whole number" + bounds;
        if (value < Minimum || value > Maximum)
            return Label + ": must be" + bounds;
        return null;
    }
}

internal static class ShapeFieldRules
{
    public static FieldRule Size(string label) => new FieldRule(label, 10, 2000);

    public static readonly FieldRule Sides = new FieldRule("Sides", 3, 12, Whole: true);
    public static readonly FieldRule Points = new FieldRule("Points", 4, 12, Whole: true);
    public static readonly FieldRule InnerPercent = new FieldRule("Inner radius (%)", 1, 99);
    public static readonly FieldRule Petals = new FieldRule("Petals", 2, 20, Whole: true);
    public static readonly FieldRule CrescentPercent = new FieldRule("Inner circle radius (%)", 10, 100);
    public static readonly FieldRule OffsetPercent = new FieldRule("Offset of the inner circle (%)", 0, 100);
    public static readonly FieldRule CornerPercent = new FieldRule("Corner radius (%)", 0, 50);
    public static readonly FieldRule Exponent = new FieldRule("Exponent m", 0.5, 4);

    // The position of an exclusion zone, from the centre of the support (a UI bound: the module takes a wider one).
    public static FieldRule ZonePosition(string label) => new FieldRule(label, -1000, 1000);

    // The two circles of a crescent must cross: the offset is above 100 less the radius of the inner circle. Null when they
    // cross. Its message names the offset, the field that is refused.
    public static string? CrescentProblem(double crescentPercent, double offsetPercent)
    {
        if (crescentPercent + offsetPercent > 100)
            return null;
        return OffsetPercent.Label + ": must be above " + Show(100 - crescentPercent)
            + " so that the two circles cross";
    }

    // A bound or a value as the messages write it: at most two decimals, no trailing zeros.
    internal static string Show(double value)
    {
        return value.ToString("0.##", CultureInfo.InvariantCulture);
    }
}
