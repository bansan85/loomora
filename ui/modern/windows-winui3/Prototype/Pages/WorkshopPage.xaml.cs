using System;
using System.Collections.Generic;
using System.Globalization;
using System.Linq;
using System.Threading.Tasks;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Automation;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Input;
using Windows.System;

namespace Loomora.WinUI.Prototype.Pages;

public sealed partial class WorkshopPage : Page
{
    // Voice mode needs speech recognition, which this system does not have: it stays disabled, with the reason.
    private const bool VoiceAvailable = false;
    private const string VoiceReason = "Speech recognition is not available on this system: manual or automatic mode is used.";

    // The results of the project as rows (thumbnail, name, facts, menu), and the path the page keeps for each result
    // once it is opened (its step and bookmarks; the player is still the prototype's until it is bound).
    private readonly Dictionary<uint, WorkshopResult> _paths = new Dictionary<uint, WorkshopResult>();

    // The result open in the player, and the nail step reached in it. No result is open at start.
    private WorkshopResult? _path;
    private uint _pathId;
    private int _step;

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
    // the results in progress (a step reached in this session) and all the results that can be started. A path
    // whose result was removed from the project is closed.
    private async void RefreshResults()
    {
        List<ResultRow> rows = await ResultRowSource.LoadAsync(ProjectState.Session, "workshop", forWorkshop: true);
        foreach (uint id in _paths.Keys.Where(id => rows.All(row => row.Id != id)).ToList())
            _paths.Remove(id);
        foreach (ResultRow row in rows)
            row.Step = _paths.TryGetValue(row.Id, out WorkshopResult? kept) ? kept.Step : 0;
        if (_path != null && rows.All(row => row.Id != _pathId))
        {
            _path = null;
            ShowPaths();
        }
        InProgressList.ItemsSource = rows.Where(row => row.Step > 0).ToList();
        AvailableList.ItemsSource = rows;
    }

    private void Continue_Click(object sender, RoutedEventArgs e)
    {
        if ((sender as FrameworkElement)?.DataContext is ResultRow row)
            OpenPath(row, row.Step);
    }

    private void StartNew_Click(object sender, RoutedEventArgs e)
    {
        if ((sender as FrameworkElement)?.DataContext is ResultRow row)
            OpenPath(row, 1);
    }

    // Opens the player on a result. Its path is made on the first open and kept by the page after that.
    private void OpenPath(ResultRow row, int step)
    {
        if (!_paths.TryGetValue(row.Id, out WorkshopResult? path))
        {
            path = new WorkshopResult(new PathRow(row.Name, row.Facts, (int)row.Record.Steps, 0),
                                      row.Record.SpoolCount > 1);
            _paths[row.Id] = path;
        }
        path.Name = row.Name;
        _path = path;
        _pathId = row.Id;
        _step = step;
        RepeatText.Text = string.Empty;
        BookmarkStatus.Text = string.Empty;
        RefreshBookmarks();
        UpdatePlayer();
        ShowPlayer();
    }

    // Bookmarks of the open result, as a list: one click moves to the step.
    private void RefreshBookmarks()
    {
        if (_path == null)
            return;
        BookmarkList.ItemsSource = _path.Bookmarks.Select(step => new WorkshopBookmark(step)).ToList();
        NoBookmarksText.Visibility = _path.Bookmarks.Count == 0 ? Visibility.Visible : Visibility.Collapsed;
    }

    // Stores the current step. A step is bookmarked once.
    private void AddBookmark_Click(object sender, RoutedEventArgs e)
    {
        if (_path == null)
            return;
        if (_path.Bookmarks.Contains(_step))
        {
            BookmarkStatus.Text = "Step " + _step + " is already bookmarked.";
            return;
        }
        _path.Bookmarks.Add(_step);
        _path.Bookmarks.Sort();
        BookmarkStatus.Text = "Bookmark added at step " + _step + ".";
        RefreshBookmarks();
    }

    private void BookmarkList_ItemClick(object sender, ItemClickEventArgs e)
    {
        if (_path == null || e.ClickedItem is not WorkshopBookmark bookmark)
            return;
        _step = bookmark.Step;
        BookmarkStatus.Text = "Moved to the bookmark at step " + _step + ".";
        UpdatePlayer();
    }

    // Back to the paths: the step reached is kept, so the result stays in progress.
    private void Back_Click(object sender, RoutedEventArgs e)
    {
        if (_path != null)
            _path.Step = _step;
        _path = null;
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

    private static int NailAt(int step) => WorkshopSample.NailAt(step);

    // Shows the open result and its current step.
    private void UpdatePlayer()
    {
        if (_path == null)
            return;

        PathTitle.Text = _path.Name + ", " + _path.Summary;
        CurrentNailText.Text = "Nail " + NailAt(_step);
        NextNailText.Text = "Next: nail " + NailAt(_step + 1);

        NailRow current = WorkshopSample.NailById(NailAt(_step));
        NailRow previous = WorkshopSample.NailById(NailAt(_step - 1));
        NailRow next = WorkshopSample.NailById(NailAt(_step + 1));
        WholePicture.Current = current;
        WholePicture.Previous = previous;
        WholePicture.Next = next;
        ZoomPicture.Current = current;
        ZoomPicture.Previous = previous;
        ZoomPicture.Next = next;
        ZoomCaption.Text = "Zoom on nail " + NailAt(_step);
        StepProgress.Maximum = _path.Steps;
        StepProgress.Value = _step;
        StepText.Text = "Step " + _step + " of " + _path.Steps;
        double used = WorkshopSample.UsedMetres(_step);
        double total = WorkshopSample.UsedMetres(_path.Steps);
        LengthProgress.Maximum = total;
        LengthProgress.Value = used;
        LengthText.Text = "Used: " + used.ToString("0.0", CultureInfo.InvariantCulture) + " m of "
            + total.ToString("0.0", CultureInfo.InvariantCulture) + " m";
        PreviousButton.IsEnabled = _step > 1;
        NextButton.IsEnabled = _step < _path.Steps;
    }

    private void NextStep()
    {
        if (_path != null && _step < _path.Steps)
        {
            _step++;
            UpdatePlayer();
        }
    }

    private void PreviousStep()
    {
        if (_path != null && _step > 1)
        {
            _step--;
            UpdatePlayer();
        }
    }

    private void NextButton_Click(object sender, RoutedEventArgs e) => NextStep();

    private void PreviousButton_Click(object sender, RoutedEventArgs e) => PreviousStep();

    private void RepeatButton_Click(object sender, RoutedEventArgs e)
    {
        if (_path == null)
            return;
        RepeatText.Text = "Repeated: current nail " + NailAt(_step) + ", then next nail " + NailAt(_step + 1) + ".";
    }

    // Unweaving (§10.3): the wizard finds the position, then the user resumes at the safe step.
    private async void LostButton_Click(object sender, RoutedEventArgs e)
    {
        WorkshopResult? path = _path;
        if (path == null)
            return;
        await Exclusive(async () =>
        {
            int? resume = await WorkshopDialogs.UnweaveAsync(XamlRoot, _step, path.Interleaved, SampleData.Spools);
            if (resume is int step)
            {
                _step = step;
                RepeatText.Text = "Resumed at step " + step + ".";
                UpdatePlayer();
            }
        });
    }

    private void ModeButtons_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        if (ModeText == null)
            return;
        switch (ModeButtons.SelectedIndex)
        {
            case 1:
                ModeText.Text = "Mode: automatic. Shown only: the prototype does not advance by itself.";
                break;
            case 2:
                ModeText.Text = "Mode: voice. Shown only: the prototype has no voice.";
                break;
            default:
                ModeText.Text = "Mode: manual. Press Next nail or Space to advance.";
                break;
        }
    }
}
