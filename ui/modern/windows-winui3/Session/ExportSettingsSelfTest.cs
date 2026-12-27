// The export settings as the project holds them: an absent object gives the defaults, a change keeps the other members, a value
// out of range is refused with its member named, the checked results are unique and unsigned, and a written value is read back
// unchanged, and the choices of a light project are read back from the application settings. Called by Settings.SelfTest.
// Each failing check is added to the list as a sentence.
using System;
using System.Collections.Generic;

namespace Loomora.WinUI.Session;

internal static class ExportSettingsSelfTest
{
    internal static void Run(List<string> failures)
    {
        string defaults = ExportSettings.Defaults.ToJson();
        Expect(failures, ExportSettings.Parse("{}", Array.Empty<uint>()).ToJson() == defaults,
               "an absent export object does not give the defaults");
        Expect(failures, ExportSettings.Defaults.SafetyMarginPercent == 10 && ExportSettings.Defaults.FeedRate == 1000,
               "the default safety margin or feed rate is not 10 or 1000");
        Expect(failures, ExportSettings.Defaults.Template.Printer == "" && ExportSettings.Defaults.Template.MarginMm == 5,
               "the default template printer or margin is not empty or 5 mm");

        ExportSettings moved = ExportSettings.Defaults with { SafetyMarginPercent = 25 };
        ExportSettings back = ExportSettings.Parse(moved.ToJson(), Array.Empty<uint>());
        Expect(failures, back.SafetyMarginPercent == 25, "the safety margin changed is not read back");
        Expect(failures, back.FeedRate == 1000 && back.Template.OverlapMm == 5 && back.NailPlanPaper == ExportPaper.A4,
               "a change of one member does not keep the other members");

        Expect(failures, Refusal(ExportSettings.Defaults with { SafetyMarginPercent = 101 }) == "safety_margin_percent must be from 0 to 100.",
               "a safety margin above 100 is not refused with its member named");
        Expect(failures, Refusal(ExportSettings.Defaults with { SafetyMarginPercent = double.NaN })?.StartsWith("safety_margin_percent", StringComparison.Ordinal) == true,
               "a safety margin that is not a number is not refused");
        Expect(failures, Refusal(ExportSettings.Defaults with { FeedRate = 0 })?.StartsWith("feed_rate", StringComparison.Ordinal) == true,
               "a feed rate of 0 is not refused with its member named");
        Expect(failures, Refusal(ExportSettings.Defaults with { FeedRate = 100001 })?.StartsWith("feed_rate", StringComparison.Ordinal) == true,
               "a feed rate above 100000 is not refused with its member named");
        Expect(failures, Refusal(WithNailFeed(0))?.StartsWith("nail_file.feed_rate", StringComparison.Ordinal) == true,
               "a G-code feed rate of 0 is not refused with its member named");
        Expect(failures, Refusal(WithTemplate(margin: 51, overlap: 5))?.StartsWith("template.margin_mm", StringComparison.Ordinal) == true,
               "a print margin above 50 mm is not refused with its member named");
        Expect(failures, Refusal(WithTemplate(margin: 5, overlap: -1))?.StartsWith("template.overlap_mm", StringComparison.Ordinal) == true,
               "a negative overlap is not refused with its member named");
        Expect(failures, Refusal(WithTemplate(margin: 0, overlap: 0)) == null && Refusal(WithTemplate(margin: 50, overlap: 0)) == null,
               "the limits 0 and 50 mm of the print margin are not accepted");
        Expect(failures, Refusal(ExportSettings.Defaults with { SafetyMarginPercent = 100, FeedRate = 100000 }) == null,
               "the limits 100 % and 100000 of the margin and feed rate are not accepted");

        uint[] results = { 3, 5, 7 };
        ExportSettings checkedSet = ExportSettings.Parse(
            "{\"transfer\":{\"profile\":\"light\",\"results\":\"selected\",\"checked\":[3,3,5,-1,\"7\",2.5,9]}}", results);
        Expect(failures, checkedSet.Transfer.Checked is { Count: 2 } && checkedSet.Transfer.Checked[0] == 3 && checkedSet.Transfer.Checked[1] == 5,
               "the checked results are not unsigned, unique and existing in the project");
        Expect(failures, checkedSet.Transfer.Profile == ExportProfile.Light && checkedSet.Transfer.Results == ExportResults.Selected,
               "the transfer profile or results choice is not read");
        ExportSettings repeated = ExportSettings.Defaults with
        {
            Transfer = new ExportTransfer(ExportProfile.Full, ExportResults.Selected, new uint[] { 4, 4 }),
        };
        Expect(failures, Refusal(repeated)?.StartsWith("transfer.checked", StringComparison.Ordinal) == true,
               "a repeated checked result is not refused with its member named");

        ExportSettings written = ExportSettings.Defaults with
        {
            SafetyMarginPercent = 37.5,
            FeedRate = 1200,
            Transfer = new ExportTransfer(ExportProfile.Light, ExportResults.Selected, new uint[] { 7, 3 }),
            Template = new ExportTemplate(ExportPaper.A3, ExportOutput.Printer, "Office \"A\"", 12.5, 0),
            NailFile = new ExportNailFile(NailFileFormat.GCode, 800),
            NailPlanPaper = ExportPaper.A3,
        };
        string text = written.ToJson();
        ExportSettings readBack = ExportSettings.Parse(text, results);
        Expect(failures, readBack.ToJson() == text, "a written export object is not read back unchanged");
        Expect(failures, readBack.Template.Printer == "Office \"A\"" && readBack.NailFile.Format == NailFileFormat.GCode,
               "the printer or the nail file format is not read back");

        CheckLightChoices(failures);
    }

    // The choices of a light project, kept in settings.json under its file: the key is stable for one file and different for
    // another, a stored choice is read back, a file with no stored choice gives the defaults, and a value that is not an
    // export object is refused.
    private static void CheckLightChoices(List<string> failures)
    {
        const string first = @"C:\projects\first.loomora";
        const string second = @"C:\projects\second.loomora";
        Expect(failures, Settings.ExportChoiceKey(first) == Settings.ExportChoiceKey(@"C:\projects\.\first.loomora"),
               "the export choice key of one project file is not stable");
        Expect(failures, Settings.ExportChoiceKey(first) != Settings.ExportChoiceKey(second),
               "two project files share one export choice key");

        Settings.WriteRawForTest("{}");
        Settings settings = Settings.Load();
        Expect(failures, ExportSettings.ParseOrDefault(settings.ExportChoice(first), Array.Empty<uint>()).ToJson() == ExportSettings.Defaults.ToJson(),
               "a light project with no stored choice does not get the defaults");
        try
        {
            settings.SetExportChoice(first, "[1]");
            failures.Add("a stored export choice that is not an object is not refused");
        }
        catch (ArgumentException)
        {
        }

        settings.SetExportChoice(first, (ExportSettings.Defaults with { SafetyMarginPercent = 30 }).ToJson());
        settings.Save();
        Settings reloaded = Settings.Load();
        Expect(failures, ExportSettings.ParseOrDefault(reloaded.ExportChoice(first), Array.Empty<uint>()).SafetyMarginPercent == 30,
               "a stored export choice of a light project is not read back");
        Expect(failures, reloaded.ExportChoice(second) == null,
               "the export choice of one light project applies to another");
    }

    // The defaults with the G-code feed rate of the nail file changed.
    private static ExportSettings WithNailFeed(double feed) =>
        ExportSettings.Defaults with { NailFile = new ExportNailFile(NailFileFormat.GCode, feed) };

    // The defaults with the print margin and the overlap changed.
    private static ExportSettings WithTemplate(double margin, double overlap) =>
        ExportSettings.Defaults with
        {
            Template = ExportSettings.Defaults.Template with { MarginMm = margin, OverlapMm = overlap },
        };

    // The reason the settings are refused, null when they are accepted.
    private static string? Refusal(ExportSettings settings) => settings.Validate();

    private static void Expect(List<string> failures, bool condition, string what)
    {
        if (!condition)
            failures.Add(what);
    }
}
