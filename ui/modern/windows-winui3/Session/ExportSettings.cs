// The export settings of the project: the choices of the export pages, kept in the export object of manifest.json. An absent
// member has its default. The object is read through loomora_editor_export_json and written through loomora_editor_set_export,
// which replaces the whole object, so a write sends every member. The core refuses a value out of range; Validate refuses it
// first, with the member named, so nothing invalid is written. A light project has no editor: its choices are kept in the
// application settings under its file (Settings.ExportChoice), and its project file is not written.
using System;
using System.Collections.Generic;
using System.Linq;
using System.Text;
using System.Text.Json.Nodes;
using System.Threading.Tasks;
using Loomora.WinUI.Prototype;

namespace Loomora.WinUI.Session;

// The paper of a template or of a nail plan.
internal enum ExportPaper
{
    A4,
    A3,
}

// Where a template goes: a PDF file, or the printer chosen on the page.
internal enum ExportOutput
{
    Pdf,
    Printer,
}

// Whether the export takes every result or only the checked ones.
internal enum ExportResults
{
    All,
    Selected,
}

// The Transfer page: the profile, the results choice and the checked results (ids of results of the project).
internal sealed record ExportTransfer(ExportProfile Profile, ExportResults Results, IReadOnlyList<uint> Checked);

// The Positioning page template: paper, output, printer (empty: the first system printer), margin and overlap in millimeters.
internal sealed record ExportTemplate(ExportPaper Paper, ExportOutput Output, string Printer, double MarginMm, double OverlapMm);

// The Positioning page nail file: its format and the feed rate of the G-code format.
internal sealed record ExportNailFile(NailFileFormat Format, double FeedRate);

// The result of a change: the settings now stored (or kept for the session), or null with the reason they are not changed.
internal sealed record ExportChange(ExportSettings? Settings, string? Refusal);

// All the export settings. SafetyMarginPercent and FeedRate belong to the Path export page; FeedRate is the G-code feed.
internal sealed record ExportSettings(double SafetyMarginPercent, double FeedRate, ExportTransfer Transfer,
                                      ExportTemplate Template, ExportNailFile NailFile, ExportPaper NailPlanPaper)
{
    // The settings of a project without an export object: the defaults the pages show.
    public static ExportSettings Defaults { get; } = new ExportSettings(
        10,
        1000,
        new ExportTransfer(ExportProfile.Full, ExportResults.All, Array.Empty<uint>()),
        new ExportTemplate(ExportPaper.A4, ExportOutput.Pdf, string.Empty, 5, 5),
        new ExportNailFile(NailFileFormat.Csv, 1000),
        ExportPaper.A4);

    // The settings of a stored export object text, or the defaults when no text is stored.
    public static ExportSettings ParseOrDefault(string? json, IReadOnlyList<uint> results) =>
        json is null ? Defaults : Parse(json, results);

    // The settings of an export object text. `results` are the ids of the results of the project: a checked id that is not one
    // of them is dropped, and so is a repeated one. An absent member keeps its default. Throws InvalidOperationException when
    // the text is not a JSON object (the core writes only objects).
    public static ExportSettings Parse(string json, IReadOnlyList<uint> results)
    {
        JsonObject root = JsonNode.Parse(json) as JsonObject
                          ?? throw new InvalidOperationException("The export settings are not a JSON object.");
        ExportSettings d = Defaults;
        JsonObject transfer = Section(root, "transfer");
        JsonObject template = Section(root, "template");
        JsonObject nailFile = Section(root, "nail_file");
        JsonObject nailPlan = Section(root, "nail_plan");
        return new ExportSettings(
            Number(root, "safety_margin_percent", d.SafetyMarginPercent),
            Number(root, "feed_rate", d.FeedRate),
            new ExportTransfer(
                Text(transfer, "profile") switch
                {
                    "light" => ExportProfile.Light,
                    "full" => ExportProfile.Full,
                    _ => d.Transfer.Profile,
                },
                Text(transfer, "results") switch
                {
                    "selected" => ExportResults.Selected,
                    "all" => ExportResults.All,
                    _ => d.Transfer.Results,
                },
                CheckedIds(transfer, results)),
            new ExportTemplate(
                Text(template, "paper") switch
                {
                    "A3" => ExportPaper.A3,
                    "A4" => ExportPaper.A4,
                    _ => d.Template.Paper,
                },
                Text(template, "output") switch
                {
                    "printer" => ExportOutput.Printer,
                    "pdf" => ExportOutput.Pdf,
                    _ => d.Template.Output,
                },
                Text(template, "printer") ?? d.Template.Printer,
                Number(template, "margin_mm", d.Template.MarginMm),
                Number(template, "overlap_mm", d.Template.OverlapMm)),
            new ExportNailFile(
                Text(nailFile, "format") switch
                {
                    "csv" => NailFileFormat.Csv,
                    "json" => NailFileFormat.Json,
                    "dxf" => NailFileFormat.Dxf,
                    "svg" => NailFileFormat.Svg,
                    "gcode" => NailFileFormat.GCode,
                    _ => d.NailFile.Format,
                },
                Number(nailFile, "feed_rate", d.NailFile.FeedRate)),
            Text(nailPlan, "paper") switch
            {
                "A3" => ExportPaper.A3,
                "A4" => ExportPaper.A4,
                _ => d.NailPlanPaper,
            });
    }

    // The export object text the core takes: every member, the sections complete.
    public string ToJson()
    {
        var checkedIds = new JsonArray();
        foreach (uint id in Transfer.Checked)
            checkedIds.Add(JsonValue.Create(id));
        var root = new JsonObject
        {
            ["safety_margin_percent"] = JsonValue.Create(SafetyMarginPercent),
            ["feed_rate"] = JsonValue.Create(FeedRate),
            ["transfer"] = new JsonObject
            {
                ["profile"] = JsonValue.Create(Transfer.Profile == ExportProfile.Light ? "light" : "full"),
                ["results"] = JsonValue.Create(Transfer.Results == ExportResults.Selected ? "selected" : "all"),
                ["checked"] = checkedIds,
            },
            ["template"] = new JsonObject
            {
                ["paper"] = JsonValue.Create(Template.Paper == ExportPaper.A3 ? "A3" : "A4"),
                ["output"] = JsonValue.Create(Template.Output == ExportOutput.Printer ? "printer" : "pdf"),
                ["printer"] = JsonValue.Create(Template.Printer),
                ["margin_mm"] = JsonValue.Create(Template.MarginMm),
                ["overlap_mm"] = JsonValue.Create(Template.OverlapMm),
            },
            ["nail_file"] = new JsonObject
            {
                ["format"] = JsonValue.Create(FormatToken(NailFile.Format)),
                ["feed_rate"] = JsonValue.Create(NailFile.FeedRate),
            },
            ["nail_plan"] = new JsonObject
            {
                ["paper"] = JsonValue.Create(NailPlanPaper == ExportPaper.A3 ? "A3" : "A4"),
            },
        };
        return root.ToJsonString();
    }

    // The reason the settings are refused, naming the member; null when they are accepted. NaN is refused by every range.
    public string? Validate()
    {
        if (!InRange(SafetyMarginPercent, 0, 100))
            return "safety_margin_percent must be from 0 to 100.";
        if (!IsFeedRate(FeedRate))
            return "feed_rate must be above 0 and at most 100000.";
        if (!IsFeedRate(NailFile.FeedRate))
            return "nail_file.feed_rate must be above 0 and at most 100000.";
        if (!InRange(Template.MarginMm, 0, 50))
            return "template.margin_mm must be from 0 to 50.";
        if (!(double.IsFinite(Template.OverlapMm) && Template.OverlapMm >= 0))
            return "template.overlap_mm must be 0 or more.";
        if (Transfer.Checked.Distinct().Count() != Transfer.Checked.Count)
            return "transfer.checked must not repeat a result.";
        return null;
    }

    // The settings the pages show, read from the open project. A light project gives its stored choices. The defaults when
    // there is no project or no editor can be opened.
    public static async Task<ExportSettings> ReadAsync(ProjectSession session)
    {
        if (!session.HasProject)
            return Defaults;
        if (session.IsReadOnly)
            return Stored(session);
        if (!(await session.EnsureEditorAsync()).Succeeded)
            return Defaults;
        return Parse(ReadJson(session.EditorHandle), session.Items(Native.KindResult));
    }

    // Applies `change` to the stored settings, checks the result and writes it. A refused change writes nothing and gives
    // the reason. A change that keeps every setting writes nothing, so that the project keeps its saved state.
    public static async Task<ExportChange> ChangeAsync(ProjectSession session, Func<ExportSettings, ExportSettings> change)
    {
        if (session.IsReadOnly)
            return ChangeStored(session, change);
        SessionResult ensured = await session.EnsureEditorAsync();
        if (!ensured.Succeeded)
            return new ExportChange(null, ensured.Reason);
        ExportSettings current = Parse(ReadJson(session.EditorHandle), session.Items(Native.KindResult));
        ExportSettings next = change(current);
        string? refusal = next.Validate();
        if (refusal != null)
            return new ExportChange(null, refusal);
        string json = next.ToJson();
        if (json == current.ToJson())
            return new ExportChange(current, null);
        SessionResult written = await session.EditAsync(editor => Native.EditorSetExport(editor, json));
        return written.Succeeded ? new ExportChange(next, null) : new ExportChange(null, written.Reason);
    }

    // Applies `change` to the choices a light project keeps in the application settings, and stores the result when it is
    // accepted. The settings file is written here, so a failure is shown with the other settings failures.
    private static ExportChange ChangeStored(ProjectSession session, Func<ExportSettings, ExportSettings> change)
    {
        if (session.Path is not { } path)
            return new ExportChange(null, "The project has no file to keep its export settings for.");
        ExportSettings next = change(Stored(session));
        string? refusal = next.Validate();
        if (refusal != null)
            return new ExportChange(null, refusal);
        Settings.Current.SetExportChoice(path, next.ToJson());
        ShellWindow.SaveSettings();
        return new ExportChange(next, null);
    }

    // The choices a light project keeps in the application settings, or the defaults when none is stored.
    private static ExportSettings Stored(ProjectSession session) =>
        session.Path is { } path
            ? ParseOrDefault(Settings.Current.ExportChoice(path), session.Items(Native.KindResult))
            : Defaults;

    private static bool InRange(double value, double min, double max) => value >= min && value <= max;

    private static bool IsFeedRate(double value) => value > 0 && value <= 100000;

    private static string FormatToken(NailFileFormat format) => format switch
    {
        NailFileFormat.Json => "json",
        NailFileFormat.Dxf => "dxf",
        NailFileFormat.Svg => "svg",
        NailFileFormat.GCode => "gcode",
        _ => "csv",
    };

    // The object of a section, empty when it is absent or not an object.
    private static JsonObject Section(JsonObject root, string name) => root[name] as JsonObject ?? new JsonObject();

    private static double Number(JsonObject section, string name, double fallback) =>
        section[name] is JsonValue value && value.TryGetValue(out double number) ? number : fallback;

    private static string? Text(JsonObject section, string name) =>
        section[name] is JsonValue value && value.TryGetValue(out string? text) ? text : null;

    // The checked ids, in the stored order: unsigned integers that are results of the project, each one once.
    private static IReadOnlyList<uint> CheckedIds(JsonObject transfer, IReadOnlyList<uint> results)
    {
        var ids = new List<uint>();
        if (transfer["checked"] is not JsonArray array)
            return ids;
        foreach (JsonNode? node in array)
        {
            if (node is JsonValue value && value.TryGetValue(out uint id) && results.Contains(id) && !ids.Contains(id))
                ids.Add(id);
        }
        return ids;
    }

    // The export object of the open editor, as text.
    private static unsafe string ReadJson(nint editor)
    {
        long length = Native.EditorExportJson(editor, null, 0);
        if (length < 0)
            throw new InvalidOperationException("The export settings cannot be read (backend code " + length + ").");
        byte[] buffer = new byte[length];
        fixed (byte* pointer = buffer)
        {
            if (Native.EditorExportJson(editor, pointer, (nuint)buffer.Length) != length)
                throw new InvalidOperationException("The export settings changed while they were read.");
        }
        return Encoding.UTF8.GetString(buffer);
    }
}
