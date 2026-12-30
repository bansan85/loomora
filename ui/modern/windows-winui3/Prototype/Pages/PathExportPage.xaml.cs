using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Threading.Tasks;
using Loomora.WinUI.Services;
using Loomora.WinUI.Session;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Automation;
using Microsoft.UI.Xaml.Controls;

namespace Loomora.WinUI.Prototype.Pages;

// The path export page: the manual instructions (text list, CSV list, illustrated data sheet) and the machine files
// (weaving G-code, structured SVG, machine JSON, machine CSV) of one result of the open project, written through
// loomora_export_instructions and loomora_export_machine (Session/ProjectSession.ResultExports.cs). Each export asks
// for its file with a save picker, runs as the session operation (progress and Cancel) and reports its outcome in
// the notice bar. A result that depends on a 3D frame is not offered.
// Source: docs/implementation/specs/004-winui3-functional-ui/tasks.md T082.
public sealed partial class PathExportPage : Page
{
    // Index of "Weaving G-code" in the machine files: the only file that takes a feed rate.
    private const int WeavingGCodeIndex = 0;

    // The machine files in the order of the radio buttons: the format of loomora_export.h, the label of its file type,
    // the suffix of the suggested file name and the extensions of the type.
    private static readonly MachineFile[] MachineFiles =
    {
        new MachineFile(Native.MachineGCode, "Weaving G-code", "-weaving", new[] { ".gcode", ".nc" }),
        new MachineFile(Native.MachineSvg, "Structured SVG", "-structured", new[] { ".svg" }),
        new MachineFile(Native.MachineJson, "Machine JSON", "-machine", new[] { ".json" }),
        new MachineFile(Native.MachineCsv, "Machine CSV", "-machine", new[] { ".csv" }),
    };

    private readonly Dictionary<Button, string> _normalHelp = new Dictionary<Button, string>();
    private readonly List<ResultChoice> _choices = new List<ResultChoice>();
    private bool _leftOut3D; // true when the project has a result on a 3D frame, which the list does not offer
    private string? _choicesKey;
    private bool _rebuilding;
    private bool _exporting;

    // The export settings of the project as the page shows them. While ShowExport sets the boxes, _showingExport keeps their
    // change events from writing back.
    private ExportSettings _export = ExportSettings.Defaults;
    private bool _showingExport;

    private static ProjectSession Session => ProjectState.Session;

    // The number fields of the page and their rules (FieldRules): a value out of range is flagged and not taken.
    private readonly FieldGate _gate = new FieldGate();

    public PathExportPage()
    {
        InitializeComponent();
        RegisterFields();
        Notice.WireAll(this);
        foreach (Button button in new[] { TextListButton, SheetButton, ExportMachineButton })
            _normalHelp[button] = AutomationProperties.GetHelpText(button);
        MachineFileRadios.SelectionChanged += (sender, e) => UpdateFeedRate();
        SafetyMarginBox.ValueChanged += (sender, e) => SetSafetyMargin();
        FeedRateBox.ValueChanged += (sender, e) => SetFeedRate();
        Loaded += PathExportPage_Loaded;
        Unloaded += PathExportPage_Unloaded;
        UpdateFeedRate();
        ReloadExport();
    }

    // True between Loaded and Unloaded. The page listens to the project only then: a page that is not shown is not reloaded.
    internal bool IsListeningToProject { get; private set; }

    internal void PathExportPage_Loaded(object sender, RoutedEventArgs e)
    {
        ProjectState.Changed -= ProjectState_Changed;
        ProjectState.Changed += ProjectState_Changed;
        IsListeningToProject = true;
    }

    // Stops the listener at once, so a change of the project after the page is left does not reload it.
    internal void PathExportPage_Unloaded(object sender, RoutedEventArgs e)
    {
        ProjectState.Changed -= ProjectState_Changed;
        IsListeningToProject = false;
    }

    private void ProjectState_Changed(object? sender, EventArgs e) => ReloadExport();

    private void PathBox_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        if (!_rebuilding)
            RefreshExport();
    }

    // The result list and the exports follow the open project. An export that cannot run is disabled, with its reason as
    // help text and in the hint under the list. A light project is exportable: every export is allowed for it.
    private void RefreshExport()
    {
        RefreshResults();
        string? reason = ExportReason();
        SetAvailability(TextListButton, reason);
        SetAvailability(SheetButton, reason);
        SetAvailability(ExportMachineButton, reason);
        PathHint.Text = reason ?? string.Empty;
        PathHint.Visibility = reason == null ? Visibility.Collapsed : Visibility.Visible;
    }

    // The list is rebuilt only when the project or its results change, and the chosen result is kept when it is still
    // there. A result that depends on a 3D frame is not offered (FR-013): it is kept in the project, not listed.
    private void RefreshResults()
    {
        string key = Session.ReaderHandle + "|" + string.Join(",", Session.Items(Native.KindResult));
        if (key == _choicesKey)
            return;
        _choicesKey = key;
        uint? previous = SelectedResult()?.Id;
        _choices.Clear();
        IReadOnlyList<ResultChoice> all = ResultChoices.Of(Session);
        _leftOut3D = all.Any(choice => choice.Is3D);
        _choices.AddRange(all.Where(choice => !choice.Is3D));
        _rebuilding = true;
        try
        {
            PathBox.Items.Clear();
            foreach (ResultChoice choice in _choices)
                PathBox.Items.Add(ItemOf(choice));
            ComboBoxItem? kept = PathBox.Items.OfType<ComboBoxItem>()
                .FirstOrDefault(item => item.Tag is uint id && id == previous);
            PathBox.SelectedItem = kept ?? PathBox.Items.OfType<ComboBoxItem>().FirstOrDefault();
        }
        finally
        {
            _rebuilding = false;
        }
    }

    private static ComboBoxItem ItemOf(ResultChoice choice)
    {
        var item = new ComboBoxItem
        {
            Content = choice.Name,
            Tag = choice.Id,
        };
        return item;
    }

    // The result chosen in the list, or null when none is.
    private ResultChoice? SelectedResult()
    {
        if (PathBox.SelectedItem is ComboBoxItem item && item.Tag is uint id)
            return _choices.Find(choice => choice.Id == id);
        return null;
    }

    // Why the exports cannot run now; null when they can. The rules are those of the Project page (a saved file, no
    // unsaved change, no operation running).
    private string? ExportReason()
    {
        string? reason = ProjectCommands.ExportDisabledReason();
        if (reason != null)
            return reason;
        if (_exporting)
            return "Another operation is in progress.";
        if (_choices.Count == 0)
            return _leftOut3D
                ? "Each result depends on a 3D frame, which is planned (3D, planned), so none can be exported."
                : "The project has no result to export.";
        return SelectedResult() != null ? null : "Choose a result to export.";
    }

    private void SetAvailability(Button button, string? reason)
    {
        button.IsEnabled = reason == null;
        AutomationProperties.SetHelpText(button, reason ?? _normalHelp[button]);
    }

    private void UpdateFeedRate()
    {
        FeedRateBox.Visibility = MachineFileRadios.SelectedIndex == WeavingGCodeIndex
            ? Visibility.Visible
            : Visibility.Collapsed;
    }

    // Text list or CSV list: the picker offers both types, and the extension of the chosen file gives the format.
    private async void TextOrCsvListButton_Click(object sender, RoutedEventArgs e)
    {
        if (StartableResult() is not { } choice || !TryMargin(out double margin))
            return;
        string options = MarginOptions(margin);
        await RunAsync(async () =>
        {
            string? path = await Pickers.PickSaveFileAsync(Handle(), UnsavedPrompt.SuggestedFileName(choice.Name) + "-list",
                new[] { ("Text list", new[] { ".txt" }), ("CSV list", new[] { ".csv" }) });
            if (path == null)
                return; // a cancelled picker is not an error
            bool csv = string.Equals(Path.GetExtension(path), ".csv", StringComparison.OrdinalIgnoreCase);
            int format = csv ? Native.InstructionsCsvList : Native.InstructionsTextList;
            await WriteAsync(csv ? "CSV list" : "Text list", choice, path,
                file => Session.ExportInstructionsAsync(file, choice.Id, format, options));
        });
    }

    private async void SheetButton_Click(object sender, RoutedEventArgs e)
    {
        if (StartableResult() is not { } choice || !TryMargin(out double margin))
            return;
        string options = MarginOptions(margin);
        await RunAsync(async () =>
        {
            string? path = await Pickers.PickSaveFileAsync(Handle(), UnsavedPrompt.SuggestedFileName(choice.Name) + "-sheet",
                new[] { ("Illustrated data sheet", new[] { ".pdf" }) });
            if (path == null)
                return; // a cancelled picker is not an error
            await WriteAsync("Illustrated data sheet", choice, path,
                file => Session.ExportInstructionsAsync(file, choice.Id, Native.InstructionsSheet, options));
        });
    }

    // The machine file chosen by the radio buttons; the feed rate is sent with the weaving G-code only.
    private async void ExportMachineButton_Click(object sender, RoutedEventArgs e)
    {
        int index = MachineFileRadios.SelectedIndex;
        if (index < 0 || index >= MachineFiles.Length || StartableResult() is not { } choice)
            return;
        MachineFile machine = MachineFiles[index];
        if (machine.Format == Native.MachineGCode && !TryFeedRate())
            return;
        string options = machine.Format == Native.MachineGCode ? FeedRateOptions(_export.FeedRate) : "{}";
        await RunAsync(async () =>
        {
            string? path = await Pickers.PickSaveFileAsync(Handle(), UnsavedPrompt.SuggestedFileName(choice.Name) + machine.Suffix,
                new[] { (machine.Label, machine.Extensions) });
            if (path == null)
                return; // a cancelled picker is not an error
            await WriteAsync(machine.Label, choice, path,
                file => Session.ExportMachineAsync(file, choice.Id, machine.Format, options));
        });
    }

    // The result to export, when the exports can run now; otherwise null, and the notice bar says why.
    private ResultChoice? StartableResult()
    {
        string? reason = ExportReason();
        if (reason != null)
        {
            ShellWindow.Current?.Notify("Export is not available. " + reason);
            return null;
        }
        return SelectedResult();
    }

    // One export at a time: the export buttons are disabled while it runs, and the session shows its progress and Cancel.
    private async Task RunAsync(Func<Task> export)
    {
        _exporting = true;
        RefreshExport();
        try
        {
            await export();
        }
        finally
        {
            _exporting = false;
            RefreshExport();
        }
    }

    // Runs one session export to `path` and reports its outcome in the notice bar: the file name on success; on a
    // cancellation, that no file was written; on a failure, the reason, what stayed unchanged and the next step.
    private static async Task WriteAsync(string label, ResultChoice choice, string path,
                                         Func<string, Task<SessionResult>> write)
    {
        SessionResult result = await write(path);
        string file = "\"" + Path.GetFileName(path) + "\"";
        if (result.Cancelled)
            ShellWindow.Current?.Notify("Export to " + file + " cancelled. " + result.Unchanged +
                                        " Export again when you are ready.");
        else if (!result.Succeeded)
            Notice.Error("Export to " + file, result.Reason, result.Unchanged, ProjectCommands.ExportNextStep(result.Code));
        else
            ShellWindow.Current?.Notify(label + " of \"" + choice.Name + "\" exported to " + file + ".");
    }

    // The number fields of the page and their rules (FieldRules).
    private void RegisterFields()
    {
        _gate.Add(SafetyMarginBox, SafetyMarginFrame, FieldRules.SafetyMargin.Problem);
        _gate.Add(FeedRateBox, FeedRateFrame, FieldRules.FeedRate.Problem);
    }

    // Reads the export settings of the open project, then shows them.
    private async void ReloadExport()
    {
        _export = await ExportSettings.ReadAsync(Session);
        ShowExport();
        RefreshExport();
    }

    // Stores one change of the export settings. A refused change keeps the stored settings and shows the reason.
    private async void ChangeExport(Func<ExportSettings, ExportSettings> change)
    {
        ExportChange result = await ExportSettings.ChangeAsync(Session, change);
        if (result.Settings is { } next)
            _export = next;
        else
            ShellWindow.Current?.Notify(result.Refusal ?? string.Empty);
    }

    // Sets the number boxes to the stored values. A change made while they are set is not written back.
    private void ShowExport()
    {
        _showingExport = true;
        try
        {
            if (SafetyMarginBox.Value != _export.SafetyMarginPercent)
                SafetyMarginBox.Value = _export.SafetyMarginPercent;
            if (FeedRateBox.Value != _export.FeedRate)
                FeedRateBox.Value = _export.FeedRate;
        }
        finally
        {
            _showingExport = false;
        }
    }

    private void SetSafetyMargin()
    {
        if (!_showingExport)
            ChangeExport(settings => settings with { SafetyMarginPercent = SafetyMarginBox.Value });
    }

    private void SetFeedRate()
    {
        if (!_showingExport)
            ChangeExport(settings => settings with { FeedRate = FeedRateBox.Value });
    }

    // The stored safety margin is exported. A box that shows a value out of range stops the export, as it did before.
    private bool TryMargin(out double margin)
    {
        margin = _export.SafetyMarginPercent;
        if (FieldRules.SafetyMargin.Problem(SafetyMarginBox.Value) is not string problem)
            return true;
        Notice.Error("Export", problem + ".", "Nothing was exported.", "Change the safety margin, then export again.");
        return false;
    }

    // The stored feed rate is exported. A box that shows a value out of range stops the export, as it did before.
    private bool TryFeedRate()
    {
        if (FieldRules.FeedRate.Problem(FeedRateBox.Value) is not string problem)
            return true;
        Notice.Error("Export", problem + ".", "Nothing was exported.", "Change the feed rate, then export again.");
        return false;
    }

    private static string MarginOptions(double margin) => "{\"safety_margin_percent\":" + Invariant(margin) + "}";

    private static string FeedRateOptions(double feed) => "{\"feed_rate\":" + Invariant(feed) + "}";

    private static string Invariant(double value) => value.ToString("R", CultureInfo.InvariantCulture);

    private static nint Handle() =>
        ShellWindow.Current is ShellWindow shell ? WinRT.Interop.WindowNative.GetWindowHandle(shell) : 0;

    private sealed record MachineFile(int Format, string Label, string Suffix, string[] Extensions);
}
