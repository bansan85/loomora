// The bounds of the number fields of a support shape and of its exclusion zone, as the shape module takes them
// (core/src/shape/shape.cpp, loomora_shape.h). The fields check a value with these rules before they take it;
// ShapeFieldRulesSelfTest checks the bounds against the module.
using System;

namespace Loomora.WinUI.Prototype;

internal static class ShapeFieldRules
{
    public static FieldRule Size(string label) => new FieldRule(label, 10, 2000);

    public static readonly FieldRule Sides = new FieldRule("Sides", 3, 50, Whole: true);
    public static readonly FieldRule Points = new FieldRule("Points", 4, 50, Whole: true);
    public static readonly FieldRule InnerPercent = new FieldRule("Inner radius (%)", 1, 99);
    public static readonly FieldRule Petals = new FieldRule("Petals", 3, 20, Whole: true);
    public static readonly FieldRule PetalWidthPercent = new FieldRule("Petal width (%)", 1, 100);
    public static readonly FieldRule CrescentPercent = new FieldRule("Circle radius (%)", 10, 100);
    public static readonly FieldRule OffsetPercent = new FieldRule("Circle offset (%)", 0, 100);
    public static readonly FieldRule CornerPercent = new FieldRule("Corner radius (%)", 0, 50);
    public static readonly FieldRule Exponent = new FieldRule("Exponent m", 0.5, 50);

    // The position of an exclusion zone, from the centre of the support (a UI bound: the module takes a wider one).
    public static FieldRule ZonePosition(string label) => new FieldRule(label, -1000, 1000);

    // The petal width of a clover with no width set, in % of the radius, for n petals: 100 tan(pi / (4 n)).
    public static double DefaultPetalWidth(int petals) => 100 * Math.Tan(Math.PI / (4.0 * petals));

    // The two circles of a crescent must cross: the offset is above 100 less the radius of the inner circle. Null when they
    // cross. Its message names the offset, the field that is refused.
    public static string? CrescentProblem(double crescentPercent, double offsetPercent)
    {
        if (crescentPercent + offsetPercent > 100)
            return null;
        return OffsetPercent.Label + ": must be above " + FieldRule.Show(100 - crescentPercent)
            + " so that the two circles cross";
    }
}
