// The checks of the rules of the title bar and of the Home page that need no UI: the tip rotation and its setting, the text
// of the validation report, the "Opened ..." words, the route of Save, the busy notice of a command and the question of New. Called by
// Settings.SelfTest. Each failing check is added to the list as a sentence.
using System;
using System.Collections.Generic;
using Loomora.WinUI.Prototype;

namespace Loomora.WinUI.Session;

internal static class HomeRulesSelfTest
{
    internal static void Run(List<string> failures)
    {
        CheckTips(failures);
        CheckTipSetting(failures);
        CheckReportText(failures);
        CheckRelativeTime(failures);
        CheckSaveRoute(failures);
        CheckBusyText(failures);
        CheckNewPrompt(failures);
        CheckTitleBarInset(failures);
    }

    // The width of the title bar column that clears the caption buttons: the inset in px at the scale of the window. A
    // minimized window reports a negative inset, which must give no room instead of an invalid column width.
    private static void CheckTitleBarInset(List<string> failures)
    {
        Expect(failures, ShellTitleBar.InsetWidth(144, 1) == 144, "title bar: the inset is kept at 100 %");
        Expect(failures, ShellTitleBar.InsetWidth(144, 1.5) == 96, "title bar: the inset is divided by the scale at 150 %");
        Expect(failures, ShellTitleBar.InsetWidth(-8, 1) == 0, "title bar: a negative inset (minimized window) gives no room");
        Expect(failures, ShellTitleBar.InsetWidth(0, 1) == 0, "title bar: a zero inset gives no room");
        Expect(failures, ShellTitleBar.InsetWidth(144, 0) == 0, "title bar: a zero scale gives no room");
        Expect(failures, ShellTitleBar.InsetWidth(double.NaN, 1) == 0, "title bar: a NaN inset gives no room");
    }

    // The question New asks before it replaces the open project: none when nothing is lost, the replace question for a
    // saved project, the unsaved-changes prompt for a project with changes.
    private static void CheckNewPrompt(List<string> failures)
    {
        Expect(failures, ProjectCommands.NewPromptFor(false, false, false) == NewPrompt.None, "new: no question without a project");
        Expect(failures, ProjectCommands.NewPromptFor(true, false, false) == NewPrompt.None,
               "new: no question for a project with no file and no change");
        Expect(failures, ProjectCommands.NewPromptFor(true, true, false) == NewPrompt.Replace, "new: a saved project asks to be replaced");
        Expect(failures, ProjectCommands.NewPromptFor(true, true, true) == NewPrompt.Unsaved,
               "new: a saved project with changes asks about the changes");
        Expect(failures, ProjectCommands.NewPromptFor(true, false, true) == NewPrompt.Unsaved,
               "new: a project with changes and no file asks about the changes");
        Expect(failures, ProjectCommands.ReplaceMessage("Demo") == "Creating a new project closes \"Demo\". Its file stays as it is.",
               "new: the replace question names the project and keeps its file");
    }

    private static void CheckTips(List<string> failures)
    {
        int count = Tips.All.Count;
        Expect(failures, count == 8, "tips: the dialog holds 8 tips");
        Expect(failures, Tips.StartIndex(-1, count) == 0, "tips: the first tip when none was shown");
        Expect(failures, Tips.StartIndex(1, count) == 2, "tips: the tip after the last one shown");
        Expect(failures, Tips.StartIndex(count - 1, count) == 0, "tips: the first tip after the last one");
        Expect(failures, Tips.StartIndex(count + 5, count) == 0, "tips: an index kept from a longer list starts at the first tip");
        Expect(failures, Tips.StartIndex(3, 0) == 0, "tips: an empty list starts at 0");
        Expect(failures, Tips.Next(count - 1, count) == 0 && Tips.Previous(0, count) == count - 1, "tips: Next and Previous wrap around");
        foreach (Tip tip in Tips.All)
            Expect(failures, tip.Title.Length > 0 && tip.Text.Length > 0 && tip.Glyph.Length == 1, "tips: each tip has a title, a text and one glyph");
    }

    private static void CheckTipSetting(List<string> failures)
    {
        Settings.WriteRawForTest("{\"tip\":4}");
        Expect(failures, Settings.Load().LastTip == 4, "settings: the last tip is read");
        Settings.WriteRawForTest("{\"tip\":-3}");
        Expect(failures, Settings.Load().LastTip == -1, "settings: a negative last tip is none");
        Settings.WriteRawForTest("{}");
        Settings settings = Settings.Load();
        Expect(failures, settings.LastTip == -1, "settings: no last tip by default");
        settings.SetLastTip(2);
        settings.Save();
        Expect(failures, Settings.Load().LastTip == 2, "settings: the saved last tip is read back");
        try
        {
            settings.SetLastTip(-1);
            failures.Add("settings: a negative last tip is refused");
        }
        catch (ArgumentOutOfRangeException)
        {
        }
    }

    private static void CheckReportText(List<string> failures)
    {
        var warning = new SessionIssue(1, 0, 0, "warn.nail_distance", "frame/1", "Nails are close.");
        var error = new SessionIssue(2, 0, 0, "entry.sha256", string.Empty, " Hash differs. ");
        var clean = new SessionReport { Path = "C:\\p\\clean.loomora", Succeeded = true };
        Expect(failures, !ReportText.Build(clean).IsWorthShowing(false), "report: a clean full file shows no popup");
        Expect(failures, ReportText.Build(clean).IsWorthShowing(true), "report: a light project shows the popup");

        var warned = new SessionReport { Path = "C:\\p\\w.loomora", Succeeded = true, Issues = new[] { warning }, Notes = new[] { "Profile: light." } };
        ReportContent warnedContent = ReportText.Build(warned);
        Expect(failures, warnedContent.IsWorthShowing(false) && warnedContent.Warnings.Count == 1 && warnedContent.Errors.Count == 0,
            "report: a warning shows the popup");
        Expect(failures, warnedContent.Warnings[0] == "warn.nail_distance: Nails are close. (frame/1)", "report: a line is code, message, entry");
        Expect(failures, warnedContent.ToPlainText() ==
            "Validation report\n\nWarnings\n- warn.nail_distance: Nails are close. (frame/1)\n\nNotes\n- Profile: light.\n",
            "report: the plain text lists the sections that have a line");

        var failed = new SessionReport { Path = "C:\\p\\bad.loomora", Succeeded = false, Reason = "The file is damaged", Issues = new[] { error } };
        ReportContent failedContent = ReportText.Build(failed);
        Expect(failures, failedContent.Source == "Open of \"bad.loomora\" failed: The file is damaged. The current project is unchanged.",
            "report: the sentence of a failed Open");
        Expect(failures, failedContent.Errors.Count == 1 && failedContent.Errors[0] == "entry.sha256: Hash differs.", "report: an error line is trimmed");
        Expect(failures, failedContent.ToPlainText().StartsWith("Validation report\n\nOpen of \"bad.loomora\" failed", StringComparison.Ordinal),
            "report: the plain text of a failed Open starts with its sentence");

        var reasonOnly = new SessionReport { Path = "C:\\p\\x.loomora", Succeeded = false, Reason = "No such file." };
        Expect(failures, ReportText.Build(reasonOnly).Errors.Count == 1, "report: a failed Open without an issue lists its reason as the error");

        Expect(failures, ReportText.Concerns(failed, null) && ReportText.Concerns(warned, "C:\\p\\w.loomora") && !ReportText.Concerns(warned, null) &&
                         !ReportText.Concerns(warned, "C:\\p\\other.loomora"),
            "report: it concerns a failed Open and the open file only");
        Expect(failures, ReportText.SuggestedFileName(warned) == "w-report", "report: the export file is named after the project file");
    }

    private static void CheckRelativeTime(List<string> failures)
    {
        var now = new DateTime(2026, 12, 6, 15, 0, 0, DateTimeKind.Utc);
        Expect(failures, RelativeTime.OpenedText("2026-12-06T01:00:00Z", now) == "Opened today", "time: today");
        Expect(failures, RelativeTime.OpenedText("2026-12-05T23:59:59Z", now) == "Opened yesterday", "time: yesterday");
        Expect(failures, RelativeTime.OpenedText("2026-12-03T10:00:00Z", now) == "Opened 3 days ago", "time: days");
        Expect(failures, RelativeTime.OpenedText("2026-11-22T10:00:00Z", now) == "Opened 2 weeks ago", "time: weeks");
        Expect(failures, RelativeTime.OpenedText("2026-08-06T10:00:00Z", now) == "Opened 4 months ago", "time: months");
        Expect(failures, RelativeTime.OpenedText("2024-12-01T10:00:00Z", now) == "Opened 2 years ago", "time: years");
        Expect(failures, RelativeTime.OpenedText("2026-12-07T10:00:00Z", now).Length == 0, "time: the future gives no text");
        Expect(failures, RelativeTime.OpenedText("yesterday", now).Length == 0 && RelativeTime.OpenedText(string.Empty, now).Length == 0,
            "time: an unreadable time gives no text");
    }

    private static void CheckSaveRoute(List<string> failures)
    {
        // hasProject, isReadOnly (light), hasPath, isDirty, isFileReadOnly
        Expect(failures, ProjectCommands.RouteOf(false, false, false, false, false) == SaveRoute.Unavailable, "save: no project, unavailable");
        Expect(failures, ProjectCommands.RouteOf(true, true, true, true, false) == SaveRoute.Unavailable, "save: a light project, unavailable");
        Expect(failures, ProjectCommands.RouteOf(true, false, false, true, false) == SaveRoute.ToPickedFile, "save: a new project asks for a file");
        Expect(failures, ProjectCommands.RouteOf(true, false, false, false, false) == SaveRoute.ToPickedFile, "save: a new project with no change asks for a file");
        Expect(failures, ProjectCommands.RouteOf(true, false, true, true, false) == SaveRoute.ToFile, "save: changes and a file write the file");
        Expect(failures, ProjectCommands.RouteOf(true, false, true, false, false) == SaveRoute.ToPickedFile, "save: no change falls back to Save as");
        Expect(failures, ProjectCommands.RouteOf(true, false, true, true, true) == SaveRoute.ToPickedFile, "save: a read-only file falls back to Save as");

        Expect(failures, ProjectCommands.SaveFallbackReason(true, false, true, false, false) == "There are no changes to save",
            "save: the reason of the fallback for no change");
        Expect(failures, ProjectCommands.SaveFallbackReason(true, false, true, true, true) == "This file is read-only",
            "save: the reason of the fallback for a read-only file");
        Expect(failures, ProjectCommands.SaveFallbackReason(true, false, true, true, false) == null &&
                         ProjectCommands.SaveFallbackReason(true, false, false, false, false) == null,
            "save: no fallback reason when Save writes the file, or when a new project asks for its file");
    }

    // A command that comes while another one runs names both: the running command, then the requested one. An idle
    // project gives no busy notice.
    private static void CheckBusyText(List<string> failures)
    {
        var rows = new (ProjectCommand Running, ProjectCommand Requested, string Notice)[]
        {
            (ProjectCommand.New, ProjectCommand.Save, "New is running: wait for it to finish, then save again."),
            (ProjectCommand.Open, ProjectCommand.Save, "Open is running: wait for it to finish, then save again."),
            (ProjectCommand.Save, ProjectCommand.Save, "Save is running: wait for it to finish, then save again."),
            (ProjectCommand.SaveAs, ProjectCommand.Save, "Save as is running: wait for it to finish, then save again."),
            (ProjectCommand.Export, ProjectCommand.Save, "Export is running: wait for it to finish, then save again."),
            (ProjectCommand.New, ProjectCommand.SaveAs, "New is running: wait for it to finish, then save as again."),
            (ProjectCommand.Open, ProjectCommand.SaveAs, "Open is running: wait for it to finish, then save as again."),
            (ProjectCommand.Save, ProjectCommand.SaveAs, "Save is running: wait for it to finish, then save as again."),
            (ProjectCommand.SaveAs, ProjectCommand.SaveAs, "Save as is running: wait for it to finish, then save as again."),
            (ProjectCommand.Export, ProjectCommand.SaveAs, "Export is running: wait for it to finish, then save as again."),
            (ProjectCommand.New, ProjectCommand.Export, "New is running: wait for it to finish, then export again."),
            (ProjectCommand.Open, ProjectCommand.Export, "Open is running: wait for it to finish, then export again."),
            (ProjectCommand.Save, ProjectCommand.Export, "Save is running: wait for it to finish, then export again."),
            (ProjectCommand.SaveAs, ProjectCommand.Export, "Save as is running: wait for it to finish, then export again."),
            (ProjectCommand.Export, ProjectCommand.Export, "Export is running: wait for it to finish, then export again."),
            (ProjectCommand.New, ProjectCommand.New, "New is running: wait for it to finish, then new again."),
            (ProjectCommand.Open, ProjectCommand.New, "Open is running: wait for it to finish, then new again."),
            (ProjectCommand.Save, ProjectCommand.New, "Save is running: wait for it to finish, then new again."),
            (ProjectCommand.SaveAs, ProjectCommand.New, "Save as is running: wait for it to finish, then new again."),
            (ProjectCommand.Export, ProjectCommand.New, "Export is running: wait for it to finish, then new again."),
            (ProjectCommand.New, ProjectCommand.Open, "New is running: wait for it to finish, then open again."),
            (ProjectCommand.Open, ProjectCommand.Open, "Open is running: wait for it to finish, then open again."),
            (ProjectCommand.Save, ProjectCommand.Open, "Save is running: wait for it to finish, then open again."),
            (ProjectCommand.SaveAs, ProjectCommand.Open, "Save as is running: wait for it to finish, then open again."),
            (ProjectCommand.Export, ProjectCommand.Open, "Export is running: wait for it to finish, then open again."),
        };
        foreach (var (running, requested, notice) in rows)
            Expect(failures, ProjectCommands.BusyText(running, requested) == notice,
                   "busy: " + requested + " while " + running + " runs must name the running command");
        Expect(failures, ProjectCommands.BusyText(ProjectCommand.None, ProjectCommand.New) == null
                         && ProjectCommands.BusyText(ProjectCommand.None, ProjectCommand.Open) == null
                         && ProjectCommands.BusyText(ProjectCommand.None, ProjectCommand.Save) == null
                         && ProjectCommands.BusyText(ProjectCommand.None, ProjectCommand.SaveAs) == null
                         && ProjectCommands.BusyText(ProjectCommand.None, ProjectCommand.Export) == null,
               "busy: an idle new, open, save, save as or export must give no busy notice");
    }

    private static void Expect(List<string> failures, bool passed, string check)
    {
        if (!passed)
            failures.Add(check);
    }
}
