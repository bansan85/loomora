// The validation report of an Open as text: its sections (errors, warnings, notes), the line that tells a failed Open,
// when the report is worth showing, and the plain text of the Copy and Export buttons of the report popup
// (Session/ReportDialog.cs). No UI type is used here, so the rules are checked by Settings.SelfTest.
using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Text;

namespace Loomora.WinUI.Session;

// A report ready to show: the sentence of a failed Open (empty after a successful one) and the three lists of lines.
internal sealed record ReportContent(string Source, IReadOnlyList<string> Errors, IReadOnlyList<string> Warnings,
                                     IReadOnlyList<string> Notes)
{
    // The popup is for a failed Open, a report with an error or a warning, and a light project (its note says so);
    // a clean full file shows none.
    public bool IsWorthShowing(bool projectIsLight) =>
        Source.Length > 0 || Errors.Count > 0 || Warnings.Count > 0 || projectIsLight;

    // The report as plain text: the title, the sentence of a failed Open, then each section that has a line, one "- " line
    // per item. Lines end with "\n".
    public string ToPlainText()
    {
        var text = new StringBuilder();
        text.Append("Validation report\n");
        if (Source.Length > 0)
            text.Append('\n').Append(Source).Append('\n');
        AppendSection(text, "Errors", Errors);
        AppendSection(text, "Warnings", Warnings);
        AppendSection(text, "Notes", Notes);
        return text.ToString();
    }

    private static void AppendSection(StringBuilder text, string heading, IReadOnlyList<string> lines)
    {
        if (lines.Count == 0)
            return;
        text.Append('\n').Append(heading).Append('\n');
        foreach (string line in lines)
            text.Append("- ").Append(line).Append('\n');
    }
}

internal static class ReportText
{
    // The content of a report. A failed Open lists its reason as the error when the backend gave none.
    public static ReportContent Build(SessionReport report)
    {
        List<string> errors = report.Issues.Where(issue => issue.IsError).Select(IssueText).ToList();
        if (!report.Succeeded && errors.Count == 0 && report.Reason.Length > 0)
            errors.Add(report.Reason);
        List<string> warnings = report.Issues.Where(issue => !issue.IsError).Select(IssueText).ToList();
        string source = report.Succeeded ? string.Empty : FailureText(report);
        return new ReportContent(source, errors, warnings, report.Notes.ToList());
    }

    // Whether the report belongs to the project that is open: a failed Open, or the file of the open project. The report of
    // a project that was replaced since (a new project, another file) is stale and shows no icon.
    public static bool Concerns(SessionReport report, string? openProjectPath) =>
        !report.Succeeded || Recents.SamePath(report.Path, openProjectPath);

    // One report line of an issue: its code, then its message, then the entry it is about.
    internal static string IssueText(SessionIssue issue)
    {
        // The code first: it is what a person quotes, and what the tests read ("entry.sha256: ...").
        string message = issue.Message.Trim();
        string text = issue.Code.Length == 0 ? message : message.Length == 0 ? issue.Code : issue.Code + ": " + message;
        return issue.Entry.Length > 0 ? text + " (" + issue.Entry + ")" : text;
    }

    // The sentence of a failed Open: the file, the reason, and that the current project is unchanged.
    private static string FailureText(SessionReport report)
    {
        string name = "\"" + Path.GetFileName(report.Path) + "\"";
        return "Open of " + name + " failed: " + Sentence(report.Reason) + " The current project is unchanged.";
    }

    private static string Sentence(string text)
    {
        string trimmed = text.Trim();
        return trimmed.Length == 0 || trimmed[trimmed.Length - 1] == '.' ? trimmed : trimmed + ".";
    }

    // The name proposed to the Export button of the report popup.
    public static string SuggestedFileName(SessionReport report) =>
        (Path.GetFileNameWithoutExtension(report.Path) is { Length: > 0 } stem ? stem : "project") + "-report";
}
