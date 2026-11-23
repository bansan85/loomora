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
// the notice bar. A result that depends on a 3D frame is listed disabled, "3D, planned", and is not exported.
// Source: specs/004-winui3-functional-ui/tasks.md T082.
public sealed partial class PathExportPage : Page
{
    // Index of "Weaving G-code" in the machine files: the only file that takes a feed rate.
    private const int WeavingGCodeIndex = 0;
    private const double MaxFeedRate = 100000;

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
    private string? _choicesKey;
    private bool _rebuilding;
    private bool _exporting;

    private static ProjectSession Session => ProjectState.Session;

    public PathExportPage()
    {
        InitializeComponent();
        Notice.WireAll(this);
        foreach (Button button in new[] { TextListButton, SheetButton, ExportMachineButton })
            _normalHelp[button] = AutomationProperties.GetHelpText(button);
        MachineFileRadios.SelectionChanged += (sender, e) => UpdateFeedRate();
        ProjectState.Changed += ProjectState_Changed;
        UpdateFeedRate();
        RefreshExport();
    }

    private void ProjectState_Changed(object? sender, EventArgs e) => RefreshExport();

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
    // there. A result that depends on a 3D frame is listed disabled, "name, 3D, planned".
    private void RefreshResults()
    {
        string key = Session.ReaderHandle + "|" + string.Join(",", Session.Items(Native.KindResult));
        if (key == _choicesKey)
            return;
        _choicesKey = key;
        uint? previous = SelectedResult()?.Id;
        _choices.Clear();
        _choices.AddRange(ResultChoices.Of(Session));
        _rebuilding = true;
        try
        {
            PathBox.Items.Clear();
            foreach (ResultChoice choice in _choices)
                PathBox.Items.Add(ItemOf(choice));
            ComboBoxItem? kept = PathBox.Items.OfType<ComboBoxItem>()
                .FirstOrDefault(item => item.IsEnabled && item.Tag is uint id && id == previous);
            PathBox.SelectedItem = kept ?? PathBox.Items.OfType<ComboBoxItem>().FirstOrDefault(item => item.IsEnabled);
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
            Content = choice.Is3D ? choice.Name + ", 3D, planned" : choice.Name,
            IsEnabled = !choice.Is3D,
            Tag = choice.Id,
        };
        if (choice.Is3D)
            AutomationProperties.SetHelpText(item,
                "This result depends on a 3D frame, which is planned and not available in this version.");
        return item;
    }

    // The result chosen in the list, or null when none is. A disabled (3D) item cannot be chosen.
    private ResultChoice? SelectedResult()
    {
        if (PathBox.SelectedItem is ComboBoxItem item && item.Tag is uint id)
            return _choices.Find(choice => choice.Id == id && !choice.Is3D);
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
            return "The project has no result to export.";
        if (SelectedResult() != null)
            return null;
        return _choices.All(choice => choice.Is3D)
            ? "Each result depends on a 3D frame, which is planned (3D, planned), so none can be exported."
            : "Choose a result to export.";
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
        double feed = 0;
        if (machine.Format == Native.MachineGCode && !TryFeedRate(out feed))
            return;
        string options = machine.Format == Native.MachineGCode ? FeedRateOptions(feed) : "{}";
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

    // The safety margin is a number from 0 to 100 (the option safety_margin_percent of the backend).
    private bool TryMargin(out double margin)
    {
        margin = SafetyMarginBox.Value;
        if (double.IsFinite(margin) && margin >= 0 && margin <= 100)
            return true;
        Notice.Error("Export", "The safety margin must be a number from 0 to 100.", "Nothing was exported.",
                     "Change the safety margin, then export again.");
        return false;
    }

    // The feed rate is above 0 and at most 100000 mm/min (the option feed_rate of the backend).
    private bool TryFeedRate(out double feed)
    {
        feed = FeedRateBox.Value;
        if (double.IsFinite(feed) && feed > 0 && feed <= MaxFeedRate)
            return true;
        Notice.Error("Export", "The feed rate must be above 0 and at most 100000 mm/min.", "Nothing was exported.",
                     "Change the feed rate, then export again.");
        return false;
    }

    private static string MarginOptions(double margin) => "{\"safety_margin_percent\":" + Invariant(margin) + "}";

    private static string FeedRateOptions(double feed) => "{\"feed_rate\":" + Invariant(feed) + "}";

    private static string Invariant(double value) => value.ToString("R", CultureInfo.InvariantCulture);

    private static nint Handle() =>
        ShellWindow.Current is ShellWindow shell ? WinRT.Interop.WindowNative.GetWindowHandle(shell) : 0;

    private sealed record MachineFile(int Format, string Label, string Suffix, string[] Extensions);
}
