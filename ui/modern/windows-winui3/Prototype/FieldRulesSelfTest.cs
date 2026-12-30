// The checks of the number fields of the pages (FieldRules) that need no UI: the message of a refused value names the field and
// its bound, an optional field takes an empty value, and a high threshold is refused against the low one. Called by
// Settings.SelfTest; each failing check is added to the list as a sentence.
using System;
using System.Collections.Generic;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;

namespace Loomora.WinUI.Prototype;

internal static class FieldRulesSelfTest
{
    internal static void Run(List<string> failures)
    {
        CheckMessages(failures);
        CheckOptionalAndCross(failures);
        CheckTypedText(failures);
        CheckHiddenBox(failures);
    }

    // A typed text that is not a number is not taken as a value: it reads NaN, which the field check refuses.
    private static void CheckTypedText(List<string> failures)
    {
        Expect(failures, FieldGate.TypedValue("12") == 12, "a typed whole number is taken");
        Expect(failures, double.IsNaN(FieldGate.TypedValue("12,5x")), "a typed text with a letter is refused, not taken");
        Expect(failures, double.IsNaN(FieldGate.TypedValue("")), "an empty typed text is refused, not taken");
        Expect(failures, FieldRules.Lambda.Problem(double.NaN) != null, "a NaN value is refused by the field check");
    }

    // A box that is not on screen holds no typed text: taking its text keeps its value.
    private static void CheckHiddenBox(List<string> failures)
    {
        var box = new NumberBox { Value = 500, Visibility = Visibility.Collapsed };
        FieldGate.TakeTypedText(box);
        Expect(failures, box.Value == 500, "a hidden number box keeps its value when its typed text is taken");
    }

    private static void Expect(List<string> failures, bool condition, string what)
    {
        if (!condition)
            failures.Add(what);
    }

    private static void CheckMessages(List<string> failures)
    {
        Equal(failures, FieldRules.Lambda.Problem(1001), "Regularization λ: must be from 0 to 1000", "lambda above 1000");
        Equal(failures, FieldRules.Lambda.Problem(0), null, "lambda 0 is taken");
        Equal(failures, FieldRules.Iterations.Problem(1.5), "Iterations: must be a whole number from 1 to 1000000", "iterations with a fraction");
        Equal(failures, FieldRules.Iterations.Problem(1000001), "Iterations: must be from 1 to 1000000", "iterations above the maximum");
        Equal(failures, FieldRules.MaxLength.Problem(0), "Maximum string length (m): must be above 0 and at most 100000", "string length zero");
        Equal(failures, FieldRules.MaxLength.Problem(100000), null, "string length 100000 is taken");
        Equal(failures, FieldRules.ErrorThreshold.Problem(-0.1), "Error threshold (%): must be from 0 to 100", "error threshold below 0");
        Equal(failures, FieldRules.TriangulationSpacing.Problem(0.001), "Spacing (mm): must be at least 0.002", "spacing below 0.002");
        Equal(failures, FieldRules.Opacity.Problem(0), "Opacity: must be from 0.001 to 1", "opacity zero");
        Equal(failures, FieldRules.FeedRate.Problem(0), "Feed rate: must be above 0 and at most 100000", "feed rate zero");
        Equal(failures, FieldRules.SafetyMargin.Problem(101), "Safety margin (%): must be from 0 to 100", "safety margin above 100");
        Equal(failures, FieldRules.Margin.Problem(51), "Margin (mm): must be from 0 to 50", "margin above 50");
        Equal(failures, FieldRules.NailNumber.Problem(0), "Nail number: must be from 1 to 4294967295", "nail number zero");
    }

    private static void CheckOptionalAndCross(List<string> failures)
    {
        Equal(failures, FieldRules.StartNail.Problem(double.NaN), null, "start nail empty is the first nail");
        Equal(failures, FieldRules.StartNail.Problem(1.5), "Start nail: must be a whole number from 0 to 4294967295", "start nail with a fraction");
        Equal(failures, FieldRules.HighThresholdProblem(40, 50), "High threshold: must be at least the low threshold", "high below low");
        Equal(failures, FieldRules.HighThresholdProblem(50, 50), null, "high equal to low is taken");
        Equal(failures, FieldRules.HighThresholdProblem(256, 50), "High threshold: must be from 0 to 255", "high above 255");
    }

    private static void Equal(List<string> failures, string? read, string? expected, string what)
    {
        if (read != expected)
            failures.Add("number field rules, " + what + ": expected " + (expected ?? "no message") + ", read " + (read ?? "no message"));
    }
}
