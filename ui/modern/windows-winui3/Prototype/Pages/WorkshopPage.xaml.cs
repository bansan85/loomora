using System.Linq;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Input;
using Windows.System;

namespace Loomora.WinUI.Prototype.Pages;

public sealed partial class WorkshopPage : Page
{
    // Content width from which the paths sit beside the player; below it, one column.
    private const double TwoColumnsMinWidth = 840;

    // The path followed and the nail step reached. No path is open at start.
    private PathRow? _path;
    private int _step;

    public WorkshopPage()
    {
        InitializeComponent();
        Notice.WireAll(this);
        InProgressList.ItemsSource = SampleData.PathRows.Where(path => path.Step > 0).ToList();
        AvailableList.ItemsSource = SampleData.PathRows;
        AddAccelerator(VirtualKey.Space, NextStep);
        AddAccelerator(VirtualKey.Right, NextStep);
        AddAccelerator(VirtualKey.Left, PreviousStep);
        SizeChanged += (sender, e) => ApplyLayout(e.NewSize.Width);
        UpdatePlayer();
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
        _path = path;
        _step = step;
        RepeatText.Text = string.Empty;
        UpdatePlayer();
    }

    // Nail shown at a step: the sample sequence, with step 124 showing its first nail (84).
    private static int NailAt(int step)
    {
        int count = SampleData.PlayerSequence.Count;
        int index = ((step - 124) % count + count) % count;
        return SampleData.PlayerSequence[index];
    }

    // Shows the open path and its current step; without a path, the empty state invites the choice.
    private void UpdatePlayer()
    {
        if (PlayerPanel == null || EmptyText == null)
            return;

        bool open = _path != null;
        PlayerPanel.Visibility = open ? Visibility.Visible : Visibility.Collapsed;
        EmptyText.Visibility = open ? Visibility.Collapsed : Visibility.Visible;
        if (_path == null)
            return;

        PathTitle.Text = _path.Name + ", " + _path.Summary;
        CurrentNailText.Text = "Nail " + NailAt(_step);
        NextNailText.Text = "Next: nail " + NailAt(_step + 1);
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

    private void ApplyLayout(double width)
    {
        bool twoColumns = width >= TwoColumnsMinWidth;
        Columns.ColumnSpacing = twoColumns ? 32 : 0;
        Columns.RowSpacing = twoColumns ? 0 : 24;
        TrayColumn.Width = twoColumns ? new GridLength(300) : new GridLength(1, GridUnitType.Star);
        PlayerColumn.Width = twoColumns ? new GridLength(1, GridUnitType.Star) : new GridLength(0);
        Grid.SetColumn(PlayerPanel, twoColumns ? 1 : 0);
        Grid.SetRow(PlayerPanel, twoColumns ? 0 : 1);
        Grid.SetColumn(EmptyText, twoColumns ? 1 : 0);
        Grid.SetRow(EmptyText, twoColumns ? 0 : 1);
    }
}
