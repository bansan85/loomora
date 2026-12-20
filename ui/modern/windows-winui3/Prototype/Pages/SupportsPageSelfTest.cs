// The checks of the Supports editor that need no UI: the width of the options column is the one of App.xaml
// (SupportOptionsWidth), two fields of a pair share a row from that width and not below it, and the outline of a support
// is the accent colour where it reads on the fill, else black or white (SupportStore.OutlineColour), and it is drawn 2 px wide
// (DrawingStyle.SupportThickness). Called by Settings.SelfTest. Each failing check is added to the list as a sentence.
using System.Collections.Generic;
using System.IO;

namespace Loomora.WinUI.Prototype.Pages;

internal static class SupportsPageSelfTest
{
    internal static void Run(List<string> failures)
    {
        CheckOptionsWidth(failures);
        CheckOutlineColour(failures);
        CheckOutlineThickness(failures);
        CheckIntroImageShipped(failures);
    }

    // The introduction of the list shows its picture from Assets, next to the executable. The build copies it from docs/ui/tabs.
    private static void CheckIntroImageShipped(List<string> failures)
    {
        Expect(failures, File.Exists(SupportsPage.IntroImagePath),
            "the introduction picture is not next to the executable (Assets/" + SupportsPage.IntroImageName + ")");
    }

    // The one support outline (DrawingStyle) is 2 px wide. The drawings of a support take that constant: NailPicture and JobStage
    // read it in their code. A check without UI cannot read the stroke of a control, so it checks the constant itself.
    private static void CheckOutlineThickness(List<string> failures)
    {
        Expect(failures, DrawingStyle.SupportThickness == 2, "the support outline must be 2 px thick (DrawingStyle.SupportThickness)");
    }

    // The accent is passed in, so the checks hold whatever the theme accent of the user is. On white the accent reads and is the
    // outline. On pure blue the accent does not read (contrast under 3:1), so the outline is white, the colour that contrasts most.
    private static void CheckOutlineColour(List<string> failures)
    {
        Windows.UI.Color accent = Windows.UI.Color.FromArgb(255, 0x00, 0x78, 0xD4);
        Expect(failures, SameRgb(SupportStore.OutlineColour(Microsoft.UI.Colors.White, accent), accent),
            "the outline of a support on white must be the accent colour");
        Expect(failures, SameRgb(SupportStore.OutlineColour(Windows.UI.Color.FromArgb(255, 0x00, 0x00, 0xFF), accent), Microsoft.UI.Colors.White),
            "the outline of a support on pure blue must be white, as the accent does not read on it");
    }

    private static bool SameRgb(Windows.UI.Color colour, Windows.UI.Color expected) =>
        colour.R == expected.R && colour.G == expected.G && colour.B == expected.B;

    // One width is both the breakpoint of the two-field rows and the widest the column grows to, so the rows share a field pair
    // exactly when the column is at its widest.
    private static void CheckOptionsWidth(List<string> failures)
    {
        Expect(failures, SupportsPage.OptionsWidth == 440, "the options column is 440 px wide at most (App.xaml SupportOptionsWidth)");
        Expect(failures, SupportsPage.SideBySideAt(440), "two fields share a row at 440 px");
        Expect(failures, !SupportsPage.SideBySideAt(439.5), "two fields are stacked below 440 px");
    }

    private static void Expect(List<string> failures, bool condition, string what)
    {
        if (!condition)
            failures.Add("supports editor, " + what);
    }
}
