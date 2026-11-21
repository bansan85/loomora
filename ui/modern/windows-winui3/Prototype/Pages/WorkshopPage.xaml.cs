using System.Linq;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Input;
using Windows.System;

namespace Loomora.WinUI.Prototype.Pages;

public sealed partial class WorkshopPage : Page
{
    // The path followed (its index in the results), its copy and the nail step reached. No path is open at start.
    private int _pathIndex = -1;
    private PathRow? _path;
    private int _step;

    public WorkshopPage()
    {
        InitializeComponent();
        Notice.WireAll(this);
        SupportRow? support = SampleData.SupportRows.FirstOrDefault(candidate => candidate.Name == "Round frame");
        WholePicture.Support = support;
        WholePicture.Nails = SampleData.Nails;
        ZoomPicture.Support = support;
        ZoomPicture.Nails = SampleData.Nails;
        AddAccelerator(VirtualKey.Space, NextStep);
        AddAccelerator(VirtualKey.Right, NextStep);
        AddAccelerator(VirtualKey.Left, PreviousStep);
        RefreshLists();
        ShowPaths();
    }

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

    // Lists the paths in progress (a step reached) and the results that can be started.
    private void RefreshLists()
    {
        InProgressList.ItemsSource = SampleData.PathRows.Where(path => path.Step > 0).ToList();
        AvailableList.ItemsSource = SampleData.PathRows.ToList();
    }

    private void Continue_Click(object sender, RoutedEventArgs e)
    {
        if ((sender as FrameworkElement)?.DataContext is PathRow path)
            OpenPath(path, path.Step);
    }

    private void StartNew_Click(object sender, RoutedEventArgs e)
    {
        if ((sender as FrameworkElement)?.DataContext is PathRow path)
            OpenPath(path, 1);
    }

    private void OpenPath(PathRow path, int step)
    {
        _pathIndex = SampleData.PathRows.IndexOf(path);
        _path = path;
        _step = step;
        RepeatText.Text = string.Empty;
        UpdatePlayer();
        ShowPlayer();
    }

    // Back to the paths: the step reached is kept, so the path stays in progress.
    private void Back_Click(object sender, RoutedEventArgs e)
    {
        if (_path != null && _pathIndex >= 0)
            SampleData.PathRows[_pathIndex] = _path with { Step = _step };
        _path = null;
        _pathIndex = -1;
        RefreshLists();
        ShowPaths();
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

    // Nail shown at a step: the sample sequence, with step 124 showing its first nail (84).
    private static int NailAt(int step)
    {
        int count = SampleData.PlayerSequence.Count;
        int index = ((step - 124) % count + count) % count;
        return SampleData.PlayerSequence[index];
    }

    private static NailRow? NailById(int id)
    {
        return SampleData.Nails.FirstOrDefault(nail => nail.Id == id);
    }

    // Shows the open path and its current step.
    private void UpdatePlayer()
    {
        if (_path == null)
            return;

        PathTitle.Text = _path.Name + ", " + _path.Summary;
        CurrentNailText.Text = "Nail " + NailAt(_step);
        NextNailText.Text = "Next: nail " + NailAt(_step + 1);

        NailRow? current = NailById(NailAt(_step));
        NailRow? previous = NailById(NailAt(_step - 1));
        WholePicture.Current = current;
        WholePicture.Previous = previous;
        ZoomPicture.Current = current;
        ZoomPicture.Previous = previous;
        ZoomCaption.Text = "Zoom on nail " + NailAt(_step);
        StepProgress.Maximum = _path.Steps;
        StepProgress.Value = _step;
        StepText.Text = "Step " + _step + " of " + _path.Steps;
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

    private async void LostButton_Click(object sender, RoutedEventArgs e)
    {
        bool accepted = await Notice.ConfirmAsync(XamlRoot,
            "Unweave: I am lost",
            "Undo the string of the last nail, then enter its number. Nothing is changed in this prototype.",
            "Continue");
        if (accepted && ShellWindow.Current is { } shell)
            shell.Notify("\"I am lost\". " + Notice.Disclaimer);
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
