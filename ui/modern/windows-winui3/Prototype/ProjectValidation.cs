// The validation report of a project, as the prototype shows it. Sample only: nothing is checked against a project.
using System;
using System.Collections.Generic;

namespace Loomora.WinUI.Prototype;

internal static class ProjectValidation
{
    // The result of a check: errors block the computation, warnings and notes do not.
    internal sealed record ValidationReport(IReadOnlyList<string> Errors, IReadOnlyList<string> Warnings, IReadOnlyList<string> Notes);

    // A plausible report for the sample project: no error, one warning, one note.
    public static ValidationReport Sample()
    {
        return new ValidationReport(
            Errors: Array.Empty<string>(),
            Warnings: new[]
            {
                "Nails of layout 'Circle 200' are closer than the minimum distance (2 mm) in 3 places.",
            },
            Notes: new[]
            {
                "Frame 1: 2D, 200 × 200 mm.",
            });
    }
}
