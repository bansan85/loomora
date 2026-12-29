using System;
using System.Collections.Generic;
using System.Linq;
using System.Threading.Tasks;
using Loomora.WinUI.Session;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Automation;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Controls.Primitives;
using Microsoft.UI.Xaml.Input;
using Microsoft.UI.Xaml.Media;
using Windows.System;

namespace Loomora.WinUI.Prototype.Pages;

public sealed partial class WorkshopPage : Page
{
    // Voice mode needs speech recognition, which this system does not have: it stays disabled, with the reason.
    private const bool VoiceAvailable = false;
    private static readonly string VoiceReason = Unavailable.Find("workshop.voice-mode")?.Reason ?? string.Empty;

    // The winding convention of the step lines, read from the settings at each call (the Settings page stores it).
    private static int Convention => WindingConvention.FromToken(Settings.Current.Winding);

    // The indexes of ModeButtons.
    private const int ManualMode = 0;
    private const int AutomaticMode = 1;
    private const int VoiceMode = 2;

    // The result open in the player: its row, its reader (a copy of its steps), the step described and the steps of
    // the result. No result is open at start.
    private ResultRow? _open;

    // The support and the nails of the layout of the open result, as the images draw them (the project's own).
    private Dictionary<uint, NailDot> _nailById = new Dictionary<uint, NailDot>();
    private WorkshopReader? _reader;
    private WorkshopStep? _current;
    private string? _openProject;
    private int _step;
    private int _steps;

    // The bookmarks of the open result (ascending steps), read from its item and written to the project. The open
    // token changes at each open or close, so a late open does not replace the result that is open now.
    private List<int> _marks = new List<int>();
    private int _openToken;

    // The number of the last RefreshResults call: only that call fills the lists.
    private int _refreshToken;

    // Automatic mode: one step per pace. The visual pulse flashes the current nail on each audio cue (a step, a repeat).
    private readonly DispatcherTimer _paceTimer = new DispatcherTimer();
    private readonly DispatcherTimer _pulseTimer = new DispatcherTimer();

    // Only one dialog at a time: a second ShowAsync would fail.
    private bool _dialogOpen;

    public WorkshopPage()
    {
        InitializeComponent();
        // Attached once the XAML is parsed: the bounds and the value of the slider then store no pace.
        PaceSlider.ValueChanged += PaceSlider_ValueChanged;
        Notice.WireAll(this);
        if (!VoiceAvailable)
        {
            VoiceRadio.IsEnabled = false;
            ToolTipService.SetToolTip(VoiceRadio, VoiceReason);
            AutomationProperties.SetHelpText(VoiceRadio, VoiceReason);
            VoiceReasonText.Text = VoiceReason;
            VoiceReasonText.Visibility = Visibility.Visible;
        }
        AddAccelerator(VirtualKey.Space, NextStep);
        AddAccelerator(VirtualKey.Right, NextStep);
        AddAccelerator(VirtualKey.Left, PreviousStep);
        _paceTimer.Tick += PaceTimer_Tick;
        _pulseTimer.Interval = TimeSpan.FromMilliseconds(400);
        _pulseTimer.Tick += PulseTimer_Tick;
        RefreshResults();
        ShowPaths();
        Loaded += WorkshopPage_Loaded;
        Unloaded += WorkshopPage_Unloaded;
    }

    // True between Loaded and Unloaded. The page listens to the project only then: a page that is not shown is not refreshed.
    internal bool IsListeningToProject { get; private set; }

    // Shown each time the page is shown (ShowSettings). The page listens to the project while it is loaded.
    internal void WorkshopPage_Loaded(object sender, RoutedEventArgs e)
    {
        ShowSettings();
        ProjectState.Changed -= ProjectState_Changed;
        ProjectState.Changed += ProjectState_Changed;
        IsListeningToProject = true;
    }

    // Stops the listener at once, so a change of the project after the page is left does not refresh it.
    internal void WorkshopPage_Unloaded(object sender, RoutedEventArgs e)
    {
        ProjectState.Changed -= ProjectState_Changed;
        IsListeningToProject = false;
    }

    // Shown each time the page is shown: the pulse switch, the mode and the pace take the stored values, and an open result
    // is described again, since the Settings page may have changed the winding convention.
    private void ShowSettings()
    {
        PulseSwitch.IsOn = Settings.Current.VisualPulse;
        ModeButtons.SelectedIndex = ModeIndex(Settings.Current.WorkshopMode);
        PaceSlider.Value = Settings.Current.WorkshopPace;
        if (_open != null)
        {
            UpdatePlayer();
            RefreshBookmarks();
        }
    }

    // The visual pulse is saved at once. A value equal to the stored one (set by ShowSettings) saves nothing.
    private void PulseSwitch_Toggled(object sender, RoutedEventArgs e)
    {
        if (PulseSwitch.IsOn == Settings.Current.VisualPulse)
            return;
        Settings.Current.SetVisualPulse(PulseSwitch.IsOn);
        ShellWindow.SaveSettings();
    }

    private void ProjectState_Changed(object? sender, EventArgs e) => RefreshResults();

    private void AddAccelerator(VirtualKey key, System.Action action)
    {
        KeyboardAccelerator accelerator = new KeyboardAccelerator { Key = key };
        accelerator.Invoked += (sender, args) =>
        {
            action();
            args.Handled = true;
        };
        KeyboardAccelerators.Add(accelerator);
    }

    // Lists the results of the project, the results on a 3D frame left out (they are not offered to the workshop):
    // the results in progress (a step saved in their progress record) and all the results that can be started. The
    // open result is closed when the project no longer holds it, or when another project is open.
    private async void RefreshResults()
    {
        // Each call reads the project as it is now. A call that finishes after a newer one has started describes an
        // older project (its thumbnails and progress records are awaited), so it must not replace the lists.
        int refresh = ++_refreshToken;
        List<ResultRow> rows = await ResultRowSource.LoadAsync(ProjectState.Session, "workshop", forWorkshop: true);
        string? projectId = ProjectState.Session.ProjectId;
        foreach (ResultRow row in rows)
        {
            // The step of a result is the one saved in its progress record (loomora_progress_load); no record, or a
            // refused one, is a result not started. The record is read after the saves asked before it.
            WorkshopProgressRecord saved = await WorkshopProgress.LoadAsync(projectId, row.Id);
            row.Step = saved.Found && IsStep(saved.Step, row) ? (int)saved.Step : 0;
        }
        if (refresh != _refreshToken)
            return;
        if (_open != null && (rows.All(row => row.Id != _open.Id) || projectId != _openProject))
        {
            CloseOpen();
            ShowPaths();
        }
        InProgressList.ItemsSource = rows.Where(row => row.Step > 0).ToList();
        AvailableList.ItemsSource = rows;
    }

    private async void Continue_Click(object sender, RoutedEventArgs e)
    {
        if ((sender as FrameworkElement)?.DataContext is ResultRow row)
            await OpenPlayerAsync(row);
    }

    private async void StartNew_Click(object sender, RoutedEventArgs e)
    {
        if ((sender as FrameworkElement)?.DataContext is ResultRow row)
            await OpenPlayerAsync(row);
    }

    // Opens the player on a result. Its progress record is loaded (loomora_progress_load) and the result resumes at the
    // step saved there. No record starts at step 1. The bookmarks come from the result item. A refused record (damaged,
    // foreign, or outside the result) starts at step 1 with a notice, and nothing is written: the record is replaced at
    // the first step change.
    private async Task OpenPlayerAsync(ResultRow row)
    {
        // The result is read from the project as it stands, so a result computed in this session is playable before any save.
        // The workshop reader keeps its own copy of the sequence: the lease is given back once it is opened.
        (ProjectSession.ReaderLease? lease, string? refusal) = await ProjectState.Session.LeaseReaderAsync();
        WorkshopReader? reader;
        using (lease)
            reader = lease == null ? null : WorkshopReader.Open(lease.Handle, row.Id);
        if (reader == null)
        {
            Notice.Error("Open of \"" + row.Name + "\" in the workshop",
                         refusal ?? "The result cannot be read from the project.", "The project is unchanged.",
                         "Check that the project is still open, then try again.");
            return;
        }
        CloseOpen();
        int token = _openToken;
        string? projectId = ProjectState.Session.ProjectId;
        _reader = reader;
        _open = row;
        _openProject = projectId;

        await LoadImagesAsync(row);
        if (token != _openToken)
            return; // another open or close came first

        WorkshopProgressRecord saved = await WorkshopProgress.LoadAsync(projectId, row.Id);
        if (token != _openToken)
            return; // another open or close came first: CloseOpen released this reader

        int start = 1;
        _marks = WorkshopBookmarks.FromItem(row.Record.Raw);
        if (saved.Found)
        {
            if (!IsStep(saved.Step, row))
                RefuseProgress(row, Native.ErrCorrupt);
            else
                start = (int)saved.Step;
        }
        else if (saved.Code != Native.ErrNotFound)
        {
            RefuseProgress(row, saved.Code);
        }

        _step = start;
        RepeatText.Text = string.Empty;
        BookmarkStatus.Text = string.Empty;
        ShowPlayer();
        UpdatePlayer();
        RefreshBookmarks();
        UpdateMode();
    }

    // Reads the support and the nails of the layout the result was computed on, so that the images show the project's
    // own nails (ReadNailDotsAsync); a result whose layout cannot be read shows
    // no nail drawing (the step text is unchanged).
    private async Task LoadImagesAsync(ResultRow row)
    {
        uint layout = row.Record.Raw["layout"] is System.Text.Json.Nodes.JsonValue lv && lv.TryGetValue(out uint l) ? l : 0;
        uint frameId = row.Record.Raw["frame"] is System.Text.Json.Nodes.JsonValue fv && fv.TryGetValue(out uint f) ? f : 0;
        FrameInfo? support = new LayoutStore(ProjectState.Session).Frames().Find(frameId);
        Dictionary<uint, NailDot> nails = support == null ? new Dictionary<uint, NailDot>() : await ReadNailDotsAsync(layout, support);
        _nailById = nails;
        var all = nails.Values.ToList();
        string background = support?.Background ?? SupportStore.DefaultBackground;
        WholeImage.Support = support;
        WholeImage.SupportBackground = background;
        WholeImage.Nails = all;
        ZoomImage.Support = support;
        ZoomImage.SupportBackground = background;
        ZoomImage.Nails = all;
    }

    // The nails of a layout as the project holds them now (a layout computed or edited in this session included), read through
    // a leased reader on a worker thread under the reader lock. Empty when the layout cannot be read.
    private static async Task<Dictionary<uint, NailDot>> ReadNailDotsAsync(uint layout, FrameInfo support)
    {
        var nails = new Dictionary<uint, NailDot>();
        (ProjectSession.ReaderLease? lease, _) = await ProjectState.Session.LeaseReaderAsync();
        using (lease)
        {
            if (lease == null)
                return nails;
            nint reader = lease.Handle;
            (double width, double height) = NailDot.SizeOf(support);
            await Task.Run(() =>
            {
                lock (BlockSources.ReaderLock)
                {
                    using NailSet? set = NailSet.FromReader(reader, layout);
                    if (set == null)
                        return;
                    for (int first = 0; first < set.Count; first += 4096)
                    {
                        NailRow[]? rows = set.ReadRows(first, Math.Min(4096, set.Count - first));
                        if (rows == null)
                            break;
                        foreach (NailRow nail in rows)
                            nails[nail.Id] = new NailDot(nail.Id, nail.X + width / 2, height / 2 - nail.Y);
                    }
                }
            });
        }
        return nails;
    }

    // A progress record that cannot be used: the notice gives the reason of its code. The C API exports no message
    // text for it, so the reason is the one of the code.
    private static void RefuseProgress(ResultRow row, int code)
    {
        Notice.Error("Resume of the progress of \"" + row.Name + "\" in the workshop", LoadReason(code),
                     "The project is unchanged, and the progress record is kept until the first step changes it.",
                     "The workshop starts at step 1: move on with Next nail or Space.");
    }

    private static string LoadReason(int code) => code switch
    {
        Native.ErrCorrupt => "The progress record is damaged, is not a progress record, or belongs to another project or result.",
        Native.ErrIo => "The progress record cannot be read.",
        _ => "The backend refuses the progress record (code " + code + ").",
    };

    // A step of the result (1 to its steps).
    private static bool IsStep(ulong step, ResultRow row) => step >= 1 && step <= (ulong)row.Record.Steps;

    // Closes the open result: the timers stop and the reader is released. The step is in the progress record, which
    // is saved at each step change, so nothing is lost on close. A pending open is cancelled by the token.
    private void CloseOpen()
    {
        _openToken++;
        _paceTimer.Stop();
        _pulseTimer.Stop();
        CurrentNailText.ClearValue(TextBlock.ForegroundProperty);
        _reader?.Dispose();
        _reader = null;
        _open = null;
        _current = null;
        _marks = new List<int>();
    }

    // Saves the progress of the open result (its step) through loomora_progress_save, on a worker thread. The value is
    // taken now. A failure is a notice, and the window keeps its step.
    private async void SaveProgress()
    {
        ResultRow? open = _open;
        if (open == null)
            return;
        int rc = await WorkshopProgress.SaveAsync(_openProject, open.Id, (ulong)_step);
        if (rc != 0)
        {
            Notice.Error("Save of the progress of \"" + open.Name + "\" in the workshop",
                         rc == Native.ErrIo ? "The progress record cannot be written."
                                            : "The backend refuses the progress record (code " + rc + ").",
                         "The project is unchanged, and the step stays in this window.",
                         "Check that the application data folder can be written, then move on again.");
        }
    }

    // Bookmarks of the open result, as a list: one click moves to the step.
    private void RefreshBookmarks()
    {
        if (_open == null || _reader == null)
            return;
        List<WorkshopBookmarkItem> items = _marks.Select(step => new WorkshopBookmarkItem(step, BookmarkText(step))).ToList();
        BookmarkList.ItemsSource = items;
        NoBookmarksText.Visibility = items.Count == 0 ? Visibility.Visible : Visibility.Collapsed;
    }

    // "Step 12, nail 84": the nail of the step, from the backend.
    private string BookmarkText(int step)
    {
        WorkshopStep? described = _reader?.Describe((ulong)step, Convention);
        return "Step " + step + (described == null ? string.Empty : ", nail " + described.Nail);
    }

    // Adds the current step to the bookmarks of the open result. The whole list is written to the project (a session
    // edit, so the project becomes dirty), and the list shown changes only once the project took it. The button is off
    // during the edit, so two adds never write lists that miss each other's step. A step is bookmarked once.
    private async void AddBookmark_Click(object sender, RoutedEventArgs e)
    {
        ResultRow? open = _open;
        if (open == null)
            return;
        int step = _step;
        if (_marks.Contains(step))
        {
            BookmarkStatus.Text = "Step " + step + " is already bookmarked.";
            return;
        }
        if (_marks.Count >= WorkshopBookmarks.Max)
        {
            BookmarkStatus.Text = "The result keeps at most " + WorkshopBookmarks.Max + " bookmarks.";
            return;
        }
        List<int> marks = WorkshopBookmarks.With(_marks, step);
        SessionResult result;
        AddBookmarkButton.IsEnabled = false;
        try
        {
            result = await ProjectState.Session.EditAsync(editor => WorkshopBookmarks.Store(editor, open.Id, marks));
        }
        finally
        {
            AddBookmarkButton.IsEnabled = true;
        }
        if (!result.Succeeded)
        {
            Notice.Error("Bookmark at step " + step + " of \"" + open.Name + "\" in the workshop", result.Reason,
                         result.Unchanged, "Try again.");
            return;
        }
        if (_open != open)
            return; // the result was closed while the edit ran
        _marks = marks;
        BookmarkStatus.Text = "Bookmark added at step " + step + ".";
        RefreshBookmarks();
    }

    private void BookmarkList_ItemClick(object sender, ItemClickEventArgs e)
    {
        if (_open == null || e.ClickedItem is not WorkshopBookmarkItem bookmark)
            return;
        _step = bookmark.Step;
        BookmarkStatus.Text = "Moved to the bookmark at step " + _step + ".";
        UpdatePlayer();
        SaveProgress();
        Cue();
    }

    // Back to the paths: the step reached is kept, so the result stays in progress.
    private void Back_Click(object sender, RoutedEventArgs e)
    {
        CloseOpen();
        RefreshResults();
        ShowPaths();
    }

    // Rename and Delete of a result: the menu of its row (Prototype/ResultRowSource.cs).
    private void ResultActions_Click(object sender, RoutedEventArgs e)
    {
        if (sender is FrameworkElement { DataContext: ResultRow row } element)
            ResultRowSource.ShowMenu(element, row);
    }

    // Runs a dialog flow unless another dialog of this page is already open.
    private async Task Exclusive(Func<Task> action)
    {
        if (_dialogOpen)
            return;
        _dialogOpen = true;
        try
        {
            await action();
        }
        finally
        {
            _dialogOpen = false;
        }
    }

    private void ShowPaths()
    {
        PathsPanel.Visibility = Visibility.Visible;
        PlayerPanel.Visibility = Visibility.Collapsed;
    }

    private void ShowPlayer()
    {
        PathsPanel.Visibility = Visibility.Collapsed;
        PlayerPanel.Visibility = Visibility.Visible;
    }

    // Shows the step reached: its line, its nails, its spool and the progress, all from the backend. The step reached
    // is recorded, so the result is in progress when the player is left.
    private void UpdatePlayer()
    {
        if (_open == null || _reader == null)
            return;
        WorkshopStep? current = _reader.Describe((ulong)_step, Convention);
        if (current == null)
        {
            Notice.Error("Step " + _step + " of \"" + _open.Name + "\"", "The step cannot be described.",
                         "The position is unchanged.", "Choose another step.");
            return;
        }
        _current = current;
        _steps = (int)current.Steps;

        PathTitle.Text = _open.Name + ", " + _open.Facts;
        CurrentNailText.Text = "Nail " + current.Nail;
        NextNailText.Text = current.NextNail == 0 ? "This is the last nail of the result." : "Next: nail " + current.NextNail;
        StepLineText.Text = current.Line;
        SpoolHintText.Text = "Spool " + (current.SpoolIndex + 1) + ", "
            + (current.Counterclockwise ? "counter-clockwise (↺)" : "clockwise (↻)") + " seen from the tip.";

        // The images draw the nails of the result's layout: the nails with these numbers are marked.
        WorkshopStep? previous = _step > 1 ? _reader.Describe((ulong)(_step - 1), Convention) : null;
        NailDot? currentNail = NailOf(current.Nail);
        NailDot? previousNail = NailOf(previous?.Nail ?? 0);
        NailDot? nextNail = NailOf(current.NextNail);
        WholeImage.Current = currentNail;
        WholeImage.Previous = previousNail;
        WholeImage.Next = nextNail;
        ZoomImage.Current = currentNail;
        ZoomImage.Previous = previousNail;
        ZoomImage.Next = nextNail;
        ZoomCaption.Text = "Zoom on nail " + current.Nail;

        StepProgress.Maximum = _steps;
        StepProgress.Value = _step;
        StepText.Text = "Step " + _step + " of " + _steps;
        LengthText.Text = "Length of string used: not computed for this result yet.";
        PreviousButton.IsEnabled = _step > 1;
        NextButton.IsEnabled = _step < _steps;
    }

    // The nail of the layout with this number (no drawing for a number the layout does not have).
    private NailDot? NailOf(uint id) => _nailById.TryGetValue(id, out NailDot? nail) ? nail : null;

    // A cue of the player (a step, a repeat) is shown when the visual pulse setting is on: the current nail flashes.
    // The pace beep setting (Settings.PaceBeep) is stored but not played: no sound call exists in this prototype yet.
    private void Cue()
    {
        if (Settings.Current.VisualPulse)
            Pulse();
    }

    private void Pulse()
    {
        if (Application.Current.Resources.TryGetValue("AccentTextFillColorPrimaryBrush", out object? brush) && brush is Brush accent)
            CurrentNailText.Foreground = accent;
        _pulseTimer.Stop();
        _pulseTimer.Start();
    }

    private void PulseTimer_Tick(object? sender, object e)
    {
        _pulseTimer.Stop();
        CurrentNailText.ClearValue(TextBlock.ForegroundProperty);
    }

    // A step change is saved in the progress record of the result (SaveProgress), on a worker thread.
    private void NextStep()
    {
        if (_open == null || _step >= _steps)
            return;
        _step++;
        UpdatePlayer();
        SaveProgress();
        Cue();
    }

    private void PreviousStep()
    {
        if (_open == null || _step <= 1)
            return;
        _step--;
        UpdatePlayer();
        SaveProgress();
        Cue();
    }

    private void NextButton_Click(object sender, RoutedEventArgs e) => NextStep();

    private void PreviousButton_Click(object sender, RoutedEventArgs e) => PreviousStep();

    // Repeats the line of the current step (the audio cue is repeated too).
    private void RepeatButton_Click(object sender, RoutedEventArgs e)
    {
        if (_open == null || _current == null)
            return;
        RepeatText.Text = "Repeated: " + _current.Line;
        Cue();
    }

    // Unweaving (§10.3), the "I am lost" wizard over loomora_workshop_unweave: the position found is the step resumed at,
    // and that step is saved like any step change. The spools are the project's, listed for an interleaved result.
    private async void LostButton_Click(object sender, RoutedEventArgs e)
    {
        ResultRow? open = _open;
        WorkshopReader? reader = _reader;
        if (open == null || reader == null)
            return;
        await Exclusive(async () =>
        {
            int? resume = await WorkshopDialogs.UnweaveAsync(XamlRoot, reader, _step, open.Record.SpoolCount > 1,
                                                             SpoolItems.Read(ProjectState.Session), Convention);
            if (resume is int step && step >= 1 && step <= _steps && _open == open)
            {
                _step = step;
                RepeatText.Text = "Resumed at step " + step + ".";
                UpdatePlayer();
                SaveProgress();
                Cue();
            }
        });
    }

    // A mode chosen is saved at once. The value ShowSettings sets is the stored one, so it saves nothing.
    private void ModeButtons_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        if (ModeText == null)
            return;
        string mode = ModeToken(ModeButtons.SelectedIndex);
        if (mode != Settings.Current.WorkshopMode)
        {
            Settings.Current.SetWorkshopMode(mode);
            ShellWindow.SaveSettings();
        }
        UpdateMode();
    }

    // A pace chosen is saved at once, as a mode is. The slider steps by one second, so the value is whole.
    private void PaceSlider_ValueChanged(object sender, RangeBaseValueChangedEventArgs e)
    {
        if (ModeText == null)
            return;
        int pace = (int)Math.Round(PaceSlider.Value);
        if (pace != Settings.Current.WorkshopPace)
        {
            Settings.Current.SetWorkshopPace(pace);
            ShellWindow.SaveSettings();
        }
        UpdateMode();
    }

    // The settings token of a mode radio (Settings.WorkshopMode).
    private static string ModeToken(int index) => index switch
    {
        AutomaticMode => "automatic",
        VoiceMode => "voice",
        _ => "manual",
    };

    // The radio of a settings token (Settings.WorkshopMode).
    private static int ModeIndex(string token) => token switch
    {
        "automatic" => AutomaticMode,
        "voice" => VoiceMode,
        _ => ManualMode,
    };

    // The mode text, and the automatic timer: it runs only in automatic mode with a result open and steps left.
    private void UpdateMode()
    {
        switch (ModeButtons.SelectedIndex)
        {
            case AutomaticMode:
                ModeText.Text = "Mode: automatic. A new step every " + (int)PaceSlider.Value + " seconds.";
                break;
            case VoiceMode:
                ModeText.Text = "Mode: voice. Shown only: the prototype has no voice.";
                break;
            default:
                ModeText.Text = "Mode: manual. Press Next nail or Space to advance.";
                break;
        }
        if (ModeButtons.SelectedIndex == AutomaticMode && _open != null && _step < _steps)
        {
            _paceTimer.Stop();
            _paceTimer.Interval = TimeSpan.FromSeconds(PaceSlider.Value);
            _paceTimer.Start();
        }
        else
        {
            _paceTimer.Stop();
        }
    }

    private void PaceTimer_Tick(object? sender, object e)
    {
        if (_open == null || _step >= _steps)
        {
            _paceTimer.Stop();
            return;
        }
        NextStep();
        if (_step >= _steps)
            _paceTimer.Stop();
    }
}

// A bookmark of the open result: its step, and the text shown for it (the step and its nail).
internal sealed record WorkshopBookmarkItem(int Step, string Text);
