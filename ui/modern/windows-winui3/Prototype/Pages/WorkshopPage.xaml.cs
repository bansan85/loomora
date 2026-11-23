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
    private const string VoiceReason = "Speech recognition is not available on this system: manual or automatic mode is used.";

    // The winding convention of the step lines. The Settings page stores the choice (T093); until it does, the default
    // of Settings applies: relative to travel.
    private const int Convention = WindingConvention.Relative;

    // The indexes of ModeButtons.
    private const int AutomaticMode = 1;
    private const int VoiceMode = 2;

    // The result open in the player: its row, its reader (a copy of its steps), the step described and the steps of
    // the result. No result is open at start.
    private ResultRow? _open;
    private WorkshopReader? _reader;
    private WorkshopStep? _current;
    private string? _openProject;
    private int _step;
    private int _steps;

    // The step reached in each result in this session (the in-progress list) and the bookmarks of each result. Kept in
    // memory: the progress store (T080) keeps them across a restart.
    private readonly Dictionary<uint, int> _reached = new Dictionary<uint, int>();
    private readonly Dictionary<uint, List<int>> _bookmarks = new Dictionary<uint, List<int>>();

    // Automatic mode: one step per pace. The visual pulse flashes the current nail on each audio cue (a step, a repeat).
    private readonly DispatcherTimer _paceTimer = new DispatcherTimer();
    private readonly DispatcherTimer _pulseTimer = new DispatcherTimer();

    // Only one dialog at a time: a second ShowAsync would fail.
    private bool _dialogOpen;

    public WorkshopPage()
    {
        InitializeComponent();
        Notice.WireAll(this);
        if (!VoiceAvailable)
        {
            VoiceRadio.IsEnabled = false;
            ToolTipService.SetToolTip(VoiceRadio, VoiceReason);
            AutomationProperties.SetHelpText(VoiceRadio, VoiceReason);
            VoiceReasonText.Text = VoiceReason;
            VoiceReasonText.Visibility = Visibility.Visible;
        }
        SupportRow? support = SampleData.SupportRows.FirstOrDefault(candidate => candidate.Name == "Round frame");
        WholePicture.Support = support;
        WholePicture.Nails = SampleData.Nails;
        ZoomPicture.Support = support;
        ZoomPicture.Nails = SampleData.Nails;
        AddAccelerator(VirtualKey.Space, NextStep);
        AddAccelerator(VirtualKey.Right, NextStep);
        AddAccelerator(VirtualKey.Left, PreviousStep);
        _paceTimer.Tick += PaceTimer_Tick;
        _pulseTimer.Interval = TimeSpan.FromMilliseconds(400);
        _pulseTimer.Tick += PulseTimer_Tick;
        RefreshResults();
        ShowPaths();
        ProjectState.Changed += ProjectState_Changed;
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
    // the results in progress (a step reached in this session) and all the results that can be started. The open
    // result is closed when the project no longer holds it, or when another project is open.
    private async void RefreshResults()
    {
        List<ResultRow> rows = await ResultRowSource.LoadAsync(ProjectState.Session, "workshop", forWorkshop: true);
        foreach (uint id in _reached.Keys.Where(id => rows.All(row => row.Id != id)).ToList())
            _reached.Remove(id);
        foreach (uint id in _bookmarks.Keys.Where(id => rows.All(row => row.Id != id)).ToList())
            _bookmarks.Remove(id);
        foreach (ResultRow row in rows)
            row.Step = _reached.TryGetValue(row.Id, out int reached) ? reached : 0;
        if (_open != null && (rows.All(row => row.Id != _open.Id) || ProjectState.Session.ProjectId != _openProject))
        {
            CloseOpen();
            ShowPaths();
        }
        InProgressList.ItemsSource = rows.Where(row => row.Step > 0).ToList();
        AvailableList.ItemsSource = rows;
    }

    private void Continue_Click(object sender, RoutedEventArgs e)
    {
        if ((sender as FrameworkElement)?.DataContext is ResultRow row)
            OpenPlayer(row, row.Step);
    }

    private void StartNew_Click(object sender, RoutedEventArgs e)
    {
        if ((sender as FrameworkElement)?.DataContext is ResultRow row)
            OpenPlayer(row, 1);
    }

    // Opens the player on a result at a step: the steps are described by the backend from a reader of the result.
    private void OpenPlayer(ResultRow row, int step)
    {
        WorkshopReader? reader = WorkshopReader.Open(ProjectState.Session.ReaderHandle, row.Id);
        if (reader == null)
        {
            Notice.Error("Open of \"" + row.Name + "\" in the workshop",
                         "The result cannot be read from the project file.", "The project is unchanged.",
                         "Check that the project file is still there, then try again.");
            return;
        }
        CloseOpen();
        _reader = reader;
        _open = row;
        _openProject = ProjectState.Session.ProjectId;
        _step = step;
        RepeatText.Text = string.Empty;
        BookmarkStatus.Text = string.Empty;
        ShowPlayer();
        UpdatePlayer();
        RefreshBookmarks();
        UpdateMode();
    }

    // Closes the open result: the timers stop, the reader is released and the step reached stays in _reached.
    private void CloseOpen()
    {
        _paceTimer.Stop();
        _pulseTimer.Stop();
        CurrentNailText.ClearValue(TextBlock.ForegroundProperty);
        _reader?.Dispose();
        _reader = null;
        _open = null;
        _current = null;
    }

    // Bookmarks of the open result, as a list: one click moves to the step.
    private void RefreshBookmarks()
    {
        if (_open == null || _reader == null)
            return;
        List<WorkshopBookmarkItem> items = BookmarksOf(_open.Id).Select(step => new WorkshopBookmarkItem(step, BookmarkText(step))).ToList();
        BookmarkList.ItemsSource = items;
        NoBookmarksText.Visibility = items.Count == 0 ? Visibility.Visible : Visibility.Collapsed;
    }

    // "Step 12, nail 84": the nail of the step, from the backend.
    private string BookmarkText(int step)
    {
        WorkshopStep? described = _reader?.Describe((ulong)step, Convention);
        return "Step " + step + (described == null ? string.Empty : ", nail " + described.Nail);
    }

    private List<int> BookmarksOf(uint id)
    {
        if (!_bookmarks.TryGetValue(id, out List<int>? marks))
        {
            marks = new List<int>();
            _bookmarks[id] = marks;
        }
        return marks;
    }

    // Stores the current step. A step is bookmarked once.
    private void AddBookmark_Click(object sender, RoutedEventArgs e)
    {
        if (_open == null)
            return;
        List<int> marks = BookmarksOf(_open.Id);
        if (marks.Contains(_step))
        {
            BookmarkStatus.Text = "Step " + _step + " is already bookmarked.";
            return;
        }
        marks.Add(_step);
        marks.Sort();
        BookmarkStatus.Text = "Bookmark added at step " + _step + ".";
        RefreshBookmarks();
    }

    private void BookmarkList_ItemClick(object sender, ItemClickEventArgs e)
    {
        if (_open == null || e.ClickedItem is not WorkshopBookmarkItem bookmark)
            return;
        _step = bookmark.Step;
        BookmarkStatus.Text = "Moved to the bookmark at step " + _step + ".";
        UpdatePlayer();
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
        _reached[_open.Id] = _step;

        PathTitle.Text = _open.Name + ", " + _open.Facts;
        CurrentNailText.Text = "Nail " + current.Nail;
        NextNailText.Text = current.NextNail == 0 ? "This is the last nail of the result." : "Next: nail " + current.NextNail;
        StepLineText.Text = current.Line;
        SpoolHintText.Text = "Spool " + (current.SpoolIndex + 1) + ", "
            + (current.Counterclockwise ? "counter-clockwise (↺)" : "clockwise (↻)") + " seen from the tip.";

        // The pictures are still the prototype's drawing: the nails of the sample that have the same number are shown.
        WorkshopStep? previous = _step > 1 ? _reader.Describe((ulong)(_step - 1), Convention) : null;
        NailRow? currentNail = SampleNail(current.Nail);
        NailRow? previousNail = SampleNail(previous?.Nail ?? 0);
        NailRow? nextNail = SampleNail(current.NextNail);
        WholePicture.Current = currentNail;
        WholePicture.Previous = previousNail;
        WholePicture.Next = nextNail;
        ZoomPicture.Current = currentNail;
        ZoomPicture.Previous = previousNail;
        ZoomPicture.Next = nextNail;
        ZoomCaption.Text = "Zoom on nail " + current.Nail;

        StepProgress.Maximum = _steps;
        StepProgress.Value = _step;
        StepText.Text = "Step " + _step + " of " + _steps;
        LengthText.Text = "Length of string used: not computed for this result yet.";
        PreviousButton.IsEnabled = _step > 1;
        NextButton.IsEnabled = _step < _steps;
    }

    // The nail of the sample with this number (no drawing for a number the sample does not have).
    private static NailRow? SampleNail(uint id) =>
        id >= 1 && id <= SampleData.Nails.Count ? SampleData.Nails[(int)id - 1] : null;

    // An audio cue of the player (a step, a repeat) is also shown when the visual pulse is on: the current nail flashes.
    private void Cue()
    {
        if (PulseSwitch.IsOn)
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

    private void NextStep()
    {
        if (_open == null || _step >= _steps)
            return;
        _step++;
        UpdatePlayer();
        Cue();
    }

    private void PreviousStep()
    {
        if (_open == null || _step <= 1)
            return;
        _step--;
        UpdatePlayer();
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

    // Unweaving (§10.3): the wizard finds the position, then the user resumes at the safe step. Still the prototype's
    // wizard until the unweaving is bound (T080); a resume step outside the result is refused.
    private async void LostButton_Click(object sender, RoutedEventArgs e)
    {
        ResultRow? open = _open;
        if (open == null)
            return;
        await Exclusive(async () =>
        {
            int? resume = await WorkshopDialogs.UnweaveAsync(XamlRoot, _step, open.Record.SpoolCount > 1, SampleData.Spools);
            if (resume is int step && step >= 1 && step <= _steps)
            {
                _step = step;
                RepeatText.Text = "Resumed at step " + step + ".";
                UpdatePlayer();
                Cue();
            }
        });
    }

    private void ModeButtons_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        if (ModeText == null)
            return;
        UpdateMode();
    }

    private void PaceSlider_ValueChanged(object sender, RangeBaseValueChangedEventArgs e)
    {
        if (ModeText == null)
            return;
        UpdateMode();
    }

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
