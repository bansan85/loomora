// The Run sub-tab of the String editor (contracts/ui.md section 4): the result name, Start, Stop and Save computation, the progress,
// the live preview with its layer slider and the residual gauge of the Compute path page, and the anchored count of an anchored
// String. The run is the core's (PathComputationSession, spec 006): the page only starts it, shows it and saves its result.
using System;
using System.Collections.Generic;
using System.ComponentModel;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Threading;
using System.Threading.Tasks;
using Loomora.WinUI.Services;
using Loomora.WinUI.Session;
using Microsoft.UI.Dispatching;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Automation;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Controls.Primitives;

namespace Loomora.WinUI.Prototype.Pages;

public sealed partial class StringPage
{
    // Sets the run: the preview stage (read only, as the Data stage is drawn), the timers of the preview and of the validation,
    // and the hooks of the job and of the graphics card, which the page holds while it is loaded.
    private void ConfigureRun()
    {
        PathStage.LayoutMode = true;
        PathStage.ReadOnly = true;
        PathStage.StoredOf = (geometry, canvas) => StringStage.PlacementOf(geometry, canvas, PathStage.ImageBoxSize);
        PathStage.PathOpened += PathStage_PathOpened;
        _previewTimer.Interval = TimeSpan.FromMilliseconds(500);
        _previewTimer.Tick += (sender, e) => _ = RefreshPreviewAsync();
        _validateTimer.Interval = TimeSpan.FromMilliseconds(200);
        _validateTimer.Tick += (sender, e) =>
        {
            _validateTimer.Stop();
            RunValidation();
        };
        Notice.WireAll(this);
        foreach (Control control in EditingControls())
            _helps[control] = AutomationProperties.GetHelpText(control);
        Loaded += (sender, e) =>
        {
            PathComputationSession.Shared.PropertyChanged -= Job_PropertyChanged;
            PathComputationSession.Shared.PropertyChanged += Job_PropertyChanged;
            GpuInfo.Shared.PropertyChanged -= Gpu_PropertyChanged;
            GpuInfo.Shared.PropertyChanged += Gpu_PropertyChanged;
            GpuInfo.Shared.Check();
            UpdateGpuItem();
            UpdateProgress();
            _ = UpdatePreviewAsync();
        };
        Unloaded += (sender, e) =>
        {
            PathComputationSession.Shared.PropertyChanged -= Job_PropertyChanged;
            GpuInfo.Shared.PropertyChanged -= Gpu_PropertyChanged;
            _previewTimer.Stop();
        };
        DisablePlanned();
        UpdateGpuItem();
        UpdateEngine();
        UpdateLayer();
        UpdateCompare();
    }

    // The preview of the run: the support and the fixed nail set as the Data stage draws them, the image with the placement of the
    // String, then the path of the job over them (RefreshPreviewAsync). A call overtaken by a later one is dropped.
    private async Task UpdatePreviewAsync()
    {
        int ticket = ++_previewTicket;
        FrameInfo? frame = _supportId is uint support ? _frames.Find(item => item.Id == support) : null;
        LayoutInfo? layout = _fixedSetId is uint set ? _layouts.Find(item => item.Id == set) : null;
        PathStage.SetSupportColour(frame?.Background);
        await StringStage.ShowSupportAsync(PathStage, Session, frame, layout, () => ticket == _previewTicket);
        if (ticket != _previewTicket)
            return;
        await StringStage.ShowImageAsync(PathStage, Session, _imageId, _geometry, _adjustments, _placement,
                                         () => ticket == _previewTicket);
        if (ticket == _previewTicket)
            await RefreshPreviewAsync();
    }

    // The strings of the job drawn over the support of the String: the segments the core computes, in the order of its steps (the
    // strings drawn so far while a run goes on). Only for the String the job was started for. A call while one is running is done after it.
    private async Task RefreshPreviewAsync()
    {
        if (_previewBusy)
        {
            _previewAgain = true;
            return;
        }
        _previewBusy = true;
        try
        {
            PathComputationSession job = PathComputationSession.Shared;
            // A click on the drawing opens the viewer only once the job is finished: the drawing at computation size is the whole path.
            PathStage.CanOpenPath = job.IsDone;
            (double Ax, double Ay, double Bx, double By)[]? segments = await job.SegmentsAsync();
            if (segments == null || job.JobString != _stringId)
            {
                PathStage.SetPath(null);
                FollowPathLayer(null, 0);
                return;
            }
            PathStage.SetPath(PathViewOf(job, segments));
            FollowPathLayer(job.JobString, segments.Length);
        }
        finally
        {
            _previewBusy = false;
            if (_previewAgain)
            {
                _previewAgain = false;
                _ = RefreshPreviewAsync();
            }
        }
    }

    private void LayerSlider_ValueChanged(object sender, RangeBaseValueChangedEventArgs e)
    {
        if (PathStage == null)
            return;
        PathStage.SetStringLines((int)Math.Round(e.NewValue));
    }

    // Sets the range of the layer slider: the lines of the path shown (FollowPathLayer); without a path, the lines of the job.
    private void UpdateLayer()
    {
        if (LinesBox == null || LayerSlider == null)
            return;
        double total = _pathLines > 0 ? _pathLines : (double.IsNaN(LinesBox.Value) ? 0 : Math.Max(0, Math.Round(LinesBox.Value)));
        LayerSlider.Maximum = total;
    }

    private void StopButton_Click(object sender, RoutedEventArgs e) => PathComputationSession.Shared.Stop();

    private void UpdateStop()
    {
        bool running = PathComputationSession.Shared.IsRunning;
        StopButton.IsEnabled = running;
        AutomationProperties.SetHelpText(StopButton, running
            ? "Stops the computation. The lines drawn so far are kept and can be saved."
            : "No computation is running.");
    }

    private async void SaveResultButton_Click(object sender, RoutedEventArgs e)
    {
        SessionResult result = await PathComputationSession.Shared.SaveAsync(Session, ResultNameBox.Text);
        if (!result.Succeeded && !result.Cancelled)
        {
            Notice.Error("Save the computation", result.Reason,
                         result.Unchanged.Length > 0 ? result.Unchanged : Unchanged, "Try again.");
        }
        UpdateJob();
    }

    // A ContentDialog cannot be shown twice at once: a second Start while the prompt is open keeps the computation, as Keep
    // does (the same rule as DependentsDialog). Showing it twice ends the application.
    private bool _discardOpen;

    private async Task<bool> ConfirmDiscardAsync()
    {
        if (_discardOpen)
            return false;
        _discardOpen = true;
        var dialog = new ContentDialog
        {
            Title = "Discard the unsaved computation?",
            Content = "The computation is not saved. Starting a new one discards it.",
            PrimaryButtonText = "Discard",
            CloseButtonText = "Keep",
            DefaultButton = ContentDialogButton.Close,
            XamlRoot = XamlRoot,
        };
        bool discard = await dialog.ShowAsync() == ContentDialogResult.Primary;
        _discardOpen = false;
        return discard;
    }

    // The run uses a lower resolution than the one chosen when its level is above the chosen one: the memory limit lowers it.
    // The chosen index is clamped to the resolutions, as the resolution box is read.
    internal static bool LowerResolutionUsed(uint level, int chosenIndex) =>
        level > Math.Clamp(chosenIndex, 0, Resolutions.Length - 1);

    // The progress of the job from the session's properties: the phase, the lines, the string, the error, the reason, the notice
    // of a lower resolution, and the progress bar.
    private void UpdateProgress()
    {
        if (ProgressPhaseText == null || LinesBox == null)
            return;
        PathComputationSession job = PathComputationSession.Shared;
        if (!job.HasJob)
        {
            ProgressPhaseText.Text = string.Empty;
            ProgressLinesText.Text = string.Empty;
            ProgressLengthText.Text = string.Empty;
            ProgressErrorText.Text = string.Empty;
            ProgressReasonText.Text = job.Error ?? string.Empty;
            ProgressLevelText.Text = string.Empty;
            ComputeProgress.Value = 0;
            return;
        }

        string lines = job.Lines.ToString("N0", CultureInfo.InvariantCulture);
        ProgressPhaseText.Text = job.Phase switch
        {
            PathComputationSession.PhasePrepare => "Preparing: checking the nails",
            PathComputationSession.PhaseRun => "Drawing: " + lines + " lines",
            PathComputationSession.PhaseFinished => "Finished",
            _ => "Stopped",
        };
        ProgressLinesText.Text = "Lines: " + lines;
        ProgressLengthText.Text = "String used: " + Math.Round(job.LengthMm).ToString("N0", CultureInfo.InvariantCulture) + " mm";
        ProgressErrorText.Text = "Error: " + job.ErrorPercent.ToString("0.0", CultureInfo.InvariantCulture) + " %";
        ProgressReasonText.Text = job.Error ?? StopText(job);

        ProgressLevelText.Text = LowerResolutionUsed(job.Level, ResolutionBox.SelectedIndex)
            ? "Lower resolution used: memory is limited"
            : string.Empty;

        double total = double.IsNaN(LinesBox.Value) ? 0 : LinesBox.Value;
        ComputeProgress.Value = total > 0 ? Math.Min(100, 100 * job.Lines / total) : 0;
    }

    // The reason the run stopped (ui-compute-path.md); empty while it runs.
    private string StopText(PathComputationSession job)
    {
        if (job.IsRunning || job.Phase == PathComputationSession.PhasePrepare)
            return string.Empty;
        if (job.Phase == PathComputationSession.PhaseFinished && job.Lines == 0)
            return PathComputationSession.NoStringText(JobOpacity(job));
        return job.StopReason switch
        {
            1 => "Line limit reached",
            2 => "String limit reached",
            3 => "Error threshold reached",
            4 => "No line improves the image",
            5 => "Stopped by you",
            _ => string.Empty,
        };
    }

    private void Job_PropertyChanged(object? sender, PropertyChangedEventArgs e)
    {
        PathComputationSession job = PathComputationSession.Shared;
        if (job.IsRunning)
        {
            if (!_previewTimer.IsRunning)
                _previewTimer.Start();
        }
        else
        {
            // Once at the end of a run; when the job is dropped the image goes too.
            _previewTimer.Stop();
            _ = RefreshPreviewAsync();
        }
        UpdateProgress();
        // A run starts or ends: the editing controls follow it (FR-016), and ApplyState updates the job too.
        ApplyState();
    }


    // A click on the drawing of the path opens the path viewer: the drawing at the computation size (its PNG, from the job), over the
    // window. The download of the viewer saves that PNG. A finished job only (CanOpenPath).
    private async void PathStage_PathOpened(object? sender, EventArgs e)
    {
        byte[]? png = await PathComputationSession.Shared.CanvasPngAsync();
        if (png == null)
        {
            ShellWindow.Current?.Notify("The drawing at computation size could not be made.");
            return;
        }
        ShellWindow.Current?.Viewer.Show(png, () => SavePathPngAsync(png));
    }

    // Saves the drawing at the computation size as a PNG, at the path the user picks.
    private async Task SavePathPngAsync(byte[] png)
    {
        nint handle = ShellWindow.Current is ShellWindow shell ? WinRT.Interop.WindowNative.GetWindowHandle(shell) : 0;
        string? path = await Pickers.PickSaveFileAsync(handle, UnsavedPrompt.SuggestedFileName(ResultNameBox.Text) + "-path",
                                                       "PNG image", ".png");
        if (path == null)
            return; // a cancelled picker is not an error
        try
        {
            await File.WriteAllBytesAsync(path, png);
            ShellWindow.Current?.Notify("The drawing at computation size is saved: " + path);
        }
        catch (IOException e)
        {
            ShellWindow.Current?.Notify("The drawing could not be saved to " + path + ": " + e.Message);
        }
    }

    // The spool the job takes, or null when the job has none or the spool is gone from the project.
    private SpoolRecord? JobSpoolRecord(PathComputationSession job)
    {
        uint? spoolId = job.JobSpool;
        return spoolId is { } id ? SpoolItems.Read(Session).FirstOrDefault(record => record.Id == id) : null;
    }

    // The opacity of the spool the job takes, or null when it is unknown.
    private double? JobOpacity(PathComputationSession job) => PathComputationSession.OpacityOf(JobSpoolRecord(job));

    // The path of the job as the stage draws it: its strings, the colour and the opacity of its spool, and its level and canvas as the
    // job's progress reports them. Until a canvas is known, the diameter of its spool gives the canvas.
    private PathView PathViewOf(PathComputationSession job, IReadOnlyList<(double Ax, double Ay, double Bx, double By)> strings)
    {
        SpoolRecord? spool = JobSpoolRecord(job);
        (uint Width, uint Height)? canvas = null;
        if (job.CanvasWidth > 0 && job.CanvasHeight > 0)
            canvas = (job.CanvasWidth, job.CanvasHeight);
        return new PathView(strings, spool?.Colour, PathComputationSession.OpacityOf(spool),
                            spool?.DiameterMm ?? 0, (int)job.Level, canvas);
    }

    // The layer runs over the lines of the path shown: its maximum is their number. A new path (none shown before, or another
    // composition) starts at its last line, so that all of it is shown. During a run the layer follows the end of a growing path
    // while it is there; a line the owner moved to is kept. Without a path (0 lines) the slider runs over the lines of the job.
    private void FollowPathLayer(uint? composition, int lines)
    {
        if (lines < 1)
        {
            _pathLines = 0;
            _pathString = null;
            UpdateLayer();
            return;
        }
        bool newPath = _pathLines == 0 || composition != _pathString;
        bool atEnd = LayerSlider.Value >= LayerSlider.Maximum;
        _pathLines = lines;
        _pathString = composition;
        UpdateLayer();
        if (newPath || atEnd)
            LayerSlider.Value = lines;
    }

    // Start computation: the String is saved through the core check, then the run starts on the saved String. An unsaved finished
    // computation is discarded only after the person confirmed it. A refused save does not start the run.
    private async void StartButton_Click(object sender, RoutedEventArgs e)
    {
        PathComputationSession job = PathComputationSession.Shared;
        if (job.HasJob && !job.IsRunning)
        {
            if (!await ConfirmDiscardAsync())
                return;
            job.Discard();
        }
        if (!await SaveWithNailRuleAsync())
        {
            UpdateJob();
            return;
        }
        StringParams? saved = JobsEntry.Strings(Session).FirstOrDefault(item => item.Id == _stringId);
        if (saved == null)
        {
            UpdateJob();
            return;
        }
        string? refusal = await job.StartAsync(Session, saved);
        // An engine refusal is shown under the engine control. Nothing starts, and Start stays enabled.
        if (refusal != null && PathComputationSession.IsEngineRefusal(refusal))
            _refusal = refusal;
        else if (refusal != null)
            ReadyText.Text = refusal;
        UpdateJob();
    }

    // The summary of the String, why Start computation is disabled (its help text, and the text under it), the state of Save
    // computation, and the anchored count. Each change of the editor ends here.
    private void UpdateJob()
    {
        string? reason = StartRefusal();
        StartButton.IsEnabled = _editing && reason == null;
        ReadyText.Text = ReadyTextOf(reason);
        AutomationProperties.SetHelpText(StartButton, reason ?? "Starts the computation of the path with the chosen inputs.");
        string? saveReason = SaveRefusal(PathComputationSession.Shared);
        SaveResultButton.IsEnabled = _editing && saveReason == null;
        AutomationProperties.SetHelpText(SaveResultButton, saveReason ?? "Saves the computation as a result of the project.");
        string? support = _supports.Find(item => item.Id == _supportId)?.Name;
        string image = _images.FirstOrDefault(item => item.Id == _imageId)?.Name ?? "no image";
        JobText.Text = "String " + NameBox.Text + " on " + (support ?? "no support") + ", image " + image + ".";
        UpdateStringDiameter();
        UpdateEngine();
        UpdateAnchoredCount();
        ScheduleValidation();
    }

    // The anchored count of an anchored String: the nails placed over the maximum, once the placement ends (spec FR-025).
    // Empty for a String that takes a fixed nail set.
    private void UpdateAnchoredCount()
    {
        AnchoredCountBox.Visibility = VisibleIf(_anchoredSetId != null);
        if (_anchoredSetId is not uint set || JobsEntry.AnchoredRulesOf(Session, set) is not AnchoredRules rules)
        {
            AnchoredCountBox.Text = string.Empty;
            return;
        }
        int placed = (int)(PathComputationSession.Shared.NailCount() ?? 0);
        AnchoredCountBox.Text = AnchoredCountText(placed, rules.Fill.Count);
    }

    // The refusal of a run in progress. Start computation gives it as its help text, and ReadyTextOf keeps it out of the text.
    internal const string RunningRefusal = "A computation is already running";

    // The text under Start computation: the refusal, empty for a run in progress (the help text of the button gives that reason).
    internal static string ReadyTextOf(string? refusal) => refusal == RunningRefusal ? string.Empty : refusal ?? string.Empty;

    // Why a run cannot start: the project, the read-only state, a run in progress, then the String's own reason (StartRefusalOf).
    // An engine refusal is shown under the engine control instead, and Start stays enabled.
    private string? StartRefusal()
    {
        if (!Session.HasProject)
            return NoProjectReason;
        if (ReadOnly.Reason(Session) is string readOnly)
            return readOnly;
        if (PathComputationSession.Shared.IsRunning)
            return RunningRefusal;
        return StartRefusalOf(CurrentStartState());
    }

    // The state Start checks: the name, the support, the image, a spool, the parameters and a nail source.
    private StartState CurrentStartState()
    {
        string? parameters = Problem();
        List<string> undelivered = UndeliveredChoices();
        if (parameters == null && undelivered.Count > 0)
            parameters = "This saved value is not available in this version: " + string.Join(", ", undelivered) + ".";
        if (parameters == null && _refusal != null && !PathComputationSession.IsEngineRefusal(_refusal))
            parameters = _refusal;
        return new StartState(NameBox.Text, _supportId != null, _imageId != null, SpoolPicker.SelectedItems.Count > 0,
            parameters, NailProblem());
    }

    private void ResultName_TextChanged(object sender, TextChangedEventArgs e)
    {
        if (!_loading)
            ApplyState();
    }

    private void UpdateStringDiameter()
    {
        if (StringDiameterText == null || SpoolPicker == null)
            return;
        var lines = new List<string>();
        foreach (SpoolItem spool in SpoolPicker.SelectedItems.OfType<SpoolItem>())
            lines.Add(spool.Name + ": " + spool.Record.DiameterMm.ToString("0.0##", CultureInfo.InvariantCulture) + " mm");
        StringDiameterText.Text = lines.Count == 0
            ? "Choose a spool: the string diameter comes from it."
            : string.Join(Environment.NewLine, lines);
    }

    // The values the page shows that this version does not deliver (FR-018): a least squares or metaheuristic algorithm and
    // the comparison. They come from the saved project only (the controls for them are disabled).
    private List<string> UndeliveredChoices()
    {
        var names = new List<string>();
        if (AlgorithmBox.SelectedIndex == 1)
            names.Add("algorithm least squares");
        else if (AlgorithmBox.SelectedIndex == 2)
            names.Add("algorithm metaheuristic");
        if (CompareCheck.IsChecked == true)
            names.Add("comparison of the weaving orders");
        return names;
    }

    // Why the result cannot be saved; null when it can.
    private string? SaveRefusal(PathComputationSession job)
    {
        if (!Session.HasProject)
            return NoProjectReason;
        if (!job.IsDone)
            return "Run the computation first";
        if (job.Lines == 0)
            return "Nothing to save: no line was drawn";
        if (ReadOnly.Reason(Session) is string readOnly)
            return readOnly;
        if (ResultNameBox.Text.Length == 0)
            return "Type a name for the result";
        return null;
    }
}
