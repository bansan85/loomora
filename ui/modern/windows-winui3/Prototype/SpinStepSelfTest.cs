// The checks of the spin step rule (SpinStep.Corrected) that need no UI: a spin of one step, up or down, gives the decimal sum,
// a typed value is kept as it is, and a change of two steps is kept as typed. Called by Settings.SelfTest. Each failing check
// is added to the list as a sentence.
using System.Collections.Generic;

namespace Loomora.WinUI.Prototype;

internal static class SpinStepSelfTest
{
    internal static void Run(List<string> failures)
    {
        CheckUpStep(failures);
        CheckDownStep(failures);
        CheckSmallSteps(failures);
        CheckTypedValue(failures);
        CheckTwoSteps(failures);
        CheckSpoolDiameterStep(failures);
    }

    // A spin up from 1 by 0.1 gives 1.1 exactly, not 1.100000001: the box adds the step as a single-precision number.
    private static void CheckUpStep(List<string> failures) =>
        Expect(failures, SpinStep.Corrected(1.0, 1.0 + 0.1f, 0.1m) == 1.1, "a spin up from 1 by 0.1 must give 1.1");

    // A spin down from 1.1 by 0.1 gives 1.0.
    private static void CheckDownStep(List<string> failures) =>
        Expect(failures, SpinStep.Corrected(1.1, 1.1 - 0.1f, 0.1m) == 1.0, "a spin down from 1.1 by 0.1 must give 1");

    // The steps of 0.05 and 0.01 are redone in decimal too.
    private static void CheckSmallSteps(List<string> failures)
    {
        Expect(failures, SpinStep.Corrected(1.0, 1.0 + 0.05f, 0.05m) == 1.05, "a spin up from 1 by 0.05 must give 1.05");
        Expect(failures, SpinStep.Corrected(1.05, 1.05 - 0.05f, 0.05m) == 1.0, "a spin down from 1.05 by 0.05 must give 1");
        Expect(failures, SpinStep.Corrected(0.1, 0.1 + 0.01f, 0.01m) == 0.11, "a spin up from 0.1 by 0.01 must give 0.11");
    }

    // A typed value is kept as it is, even when it is not a multiple of the step.
    private static void CheckTypedValue(List<string> failures) =>
        Expect(failures, SpinStep.Corrected(1.0, 1.25, 0.1m) == 1.25, "a typed value 1.25 must be kept");

    // A change of two steps is kept as typed, not redone.
    private static void CheckTwoSteps(List<string> failures) =>
        Expect(failures, SpinStep.Corrected(1.0, 1.2, 0.1m) == 1.2, "a change of two steps must be kept as typed");

    // The diameter of a spool steps from 0.1: a spin up from 0.1 by 0.1 gives 0.2.
    private static void CheckSpoolDiameterStep(List<string> failures) =>
        Expect(failures, SpinStep.Corrected(0.1, 0.1 + 0.1f, 0.1m) == 0.2, "a spin up from 0.1 by 0.1 must give 0.2");

    private static void Expect(List<string> failures, bool condition, string what)
    {
        if (!condition)
            failures.Add("spin step, " + what);
    }
}
