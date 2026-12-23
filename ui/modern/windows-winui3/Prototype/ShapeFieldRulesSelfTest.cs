// The checks of the field rules of the support shape (ShapeFieldRules) that need no UI: each bound is the one the shape
// module accepts (SupportStore.Resolve asks it), a value beyond a bound is refused, and the message of a refused value
// names the field. Called by Settings.SelfTest; each failing check is added to the list as a sentence.
using System;
using System.Collections.Generic;
using Loomora.WinUI.Session;

namespace Loomora.WinUI.Prototype;

internal static class ShapeFieldRulesSelfTest
{
    internal static void Run(List<string> failures)
    {
        CheckModuleBounds(failures);
        CheckMessages(failures);
        CheckCrescent(failures);
        CheckCloverShapes(failures);
        CheckNamesAndDefaults(failures);
    }

    // The names of the crescent fields and the default petal width of a clover, by its number of petals.
    private static void CheckNamesAndDefaults(List<string> failures)
    {
        Equal(failures, ShapeFieldRules.CrescentPercent.Label, "Circle radius (%)", "crescent field name");
        Equal(failures, ShapeFieldRules.OffsetPercent.Label, "Circle offset (%)", "offset field name");
        Expect(failures, Math.Abs(ShapeFieldRules.DefaultPetalWidth(3) - 26.79) < 0.05,
               "the default petal width of 3 petals is 26.8");
        Expect(failures, Math.Abs(ShapeFieldRules.DefaultPetalWidth(4) - 19.89) < 0.05,
               "the default petal width of 4 petals is 19.9");
    }

    // The clover takes the fewest and the most petals.
    private static void CheckCloverShapes(List<string> failures)
    {
        foreach (string shape in new[] { "Clover" })
        {
            foreach (int petals in new[] { 3, 20 })
            {
                Expect(failures, SupportStore.Resolve(new ShapeSpec(shape, 200, 200, new ShapeDetails(Petals: petals)), null, out _) != null,
                       shape + ": the module must take " + petals + " petals");
            }
        }
        Expect(failures, Array.IndexOf(FixedNailsSession.NailingAreaShapes, "clover_disk") < 0,
               "the removed token clover_disk is not a nailing area shape");
    }

    // A field with a bound the module takes: the bound is accepted and a value beyond it is refused. The offset of a crescent
    // has no accepted lower bound (the circles must cross), so only its refusal beyond both bounds is checked.
    private sealed record BoundCase(string Field, FieldRule Rule, Func<double, ShapeSpec> Make, bool LowerIsTaken);

    private static void CheckModuleBounds(List<string> failures)
    {
        var cases = new[]
        {
            new BoundCase("width_mm", ShapeFieldRules.Size("Width (mm)"), v => new ShapeSpec("Rectangle", v, 200, new ShapeDetails()), true),
            new BoundCase("height_mm", ShapeFieldRules.Size("Height (mm)"), v => new ShapeSpec("Rectangle", 200, v, new ShapeDetails()), true),
            new BoundCase("sides", ShapeFieldRules.Sides, v => new ShapeSpec("Regular polygon", 200, 200, new ShapeDetails(Sides: (int)v)), true),
            new BoundCase("points", ShapeFieldRules.Points, v => new ShapeSpec("Star", 200, 200, new ShapeDetails(Points: (int)v)), true),
            new BoundCase("inner_percent", ShapeFieldRules.InnerPercent, v => new ShapeSpec("Star", 200, 200, new ShapeDetails(InnerPercent: v)), true),
            new BoundCase("petals", ShapeFieldRules.Petals, v => new ShapeSpec("Clover", 200, 200, new ShapeDetails(Petals: (int)v)), true),
            new BoundCase("petal_width_percent", ShapeFieldRules.PetalWidthPercent, v => new ShapeSpec("Clover", 200, 200, new ShapeDetails(PetalWidthPercent: v)), true),
            new BoundCase("crescent_percent", ShapeFieldRules.CrescentPercent, v => new ShapeSpec("Crescent moon", 200, 200, new ShapeDetails(CrescentPercent: v, OffsetPercent: 95)), true),
            new BoundCase("offset_percent", ShapeFieldRules.OffsetPercent, v => new ShapeSpec("Crescent moon", 200, 200, new ShapeDetails(CrescentPercent: 100, OffsetPercent: v)), false),
            new BoundCase("corner_percent", ShapeFieldRules.CornerPercent, v => new ShapeSpec("Rectangle", 200, 200, new ShapeDetails(CornerPercent: v)), true),
            new BoundCase("exponent", ShapeFieldRules.Exponent, v => new ShapeSpec("Drop", 200, 200, new ShapeDetails(Exponent: v)), true),
        };
        foreach (BoundCase c in cases)
            CheckBounds(failures, c);
    }

    private static void CheckBounds(List<string> failures, BoundCase c)
    {
        // A whole field has no value between two whole bounds, so its beyond is one unit; the others take 0.01.
        double beyond = c.Rule.Whole ? 1 : 0.01;
        string what = c.Field + " (" + c.Rule.Label + ")";
        Expect(failures, Accepts(c.Make, c.Rule.Maximum), what + ": the module must take the maximum " + c.Rule.Maximum);
        Expect(failures, !Accepts(c.Make, c.Rule.Maximum + beyond), what + ": the module must refuse a value above the maximum");
        Expect(failures, !Accepts(c.Make, c.Rule.Minimum - beyond), what + ": the module must refuse a value below the minimum");
        if (c.LowerIsTaken)
            Expect(failures, Accepts(c.Make, c.Rule.Minimum), what + ": the module must take the minimum " + c.Rule.Minimum);
        else
            Expect(failures, !Accepts(c.Make, c.Rule.Minimum), what + ": the module must refuse the minimum (the circles do not cross)");
    }

    private static bool Accepts(Func<double, ShapeSpec> make, double value)
    {
        return SupportStore.Resolve(make(value), null, out _) != null;
    }

    private static void CheckMessages(List<string> failures)
    {
        Equal(failures, ShapeFieldRules.CornerPercent.Problem(60), "Corner radius (%): must be from 0 to 50", "corner above 50");
        Equal(failures, ShapeFieldRules.CornerPercent.Problem(-1), "Corner radius (%): must be from 0 to 50", "corner below 0");
        Equal(failures, ShapeFieldRules.CornerPercent.Problem(25), null, "corner 25 is taken");
        Equal(failures, ShapeFieldRules.CornerPercent.Problem(double.NaN), "Corner radius (%): must be a number", "corner empty");
        Equal(failures, ShapeFieldRules.Size("Width (mm)").Problem(0), "Width (mm): must be from 10 to 2000", "width zero");
        Equal(failures, ShapeFieldRules.Size("Width (mm)").Problem(-5), "Width (mm): must be from 10 to 2000", "width negative");
        Equal(failures, ShapeFieldRules.Sides.Problem(4.5), "Sides: must be a whole number from 3 to 50", "sides fraction");
        Equal(failures, ShapeFieldRules.Sides.Problem(5), null, "sides 5 is taken");
        Equal(failures, ShapeFieldRules.Exponent.Problem(0.25), "Exponent m: must be from 0.5 to 50", "exponent below 0.5");
        Equal(failures, ShapeFieldRules.ZonePosition("X (mm from the centre)").Problem(1001),
              "X (mm from the centre): must be from -1000 to 1000", "zone x above 1000");
    }

    private static void CheckCrescent(List<string> failures)
    {
        Equal(failures, ShapeFieldRules.CrescentProblem(80, 20),
              "Circle offset (%): must be above 20 so that the two circles cross", "crescent 80 with offset 20");
        Equal(failures, ShapeFieldRules.CrescentProblem(80, 20.5), null, "crescent 80 with offset 20.5 is taken");
        Expect(failures, SupportStore.Resolve(new ShapeSpec("Crescent moon", 200, 200, new ShapeDetails(CrescentPercent: 80, OffsetPercent: 20)), null, out _) == null,
               "crescent: the module must refuse an offset of 20 with an inner circle of 80");
        Expect(failures, SupportStore.Resolve(new ShapeSpec("Crescent moon", 200, 200, new ShapeDetails(CrescentPercent: 80, OffsetPercent: 20.5)), null, out _) != null,
               "crescent: the module must take an offset of 20.5 with an inner circle of 80");
    }

    private static void Equal(List<string> failures, string? read, string? expected, string what)
    {
        if (read != expected)
            failures.Add("shape field rules, " + what + ": expected " + (expected ?? "no message") + ", read " + (read ?? "no message"));
    }

    private static void Expect(List<string> failures, bool condition, string what)
    {
        if (!condition)
            failures.Add("shape field rules, " + what);
    }
}
