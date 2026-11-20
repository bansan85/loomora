// Workshop player window: sample step over static data, nothing is saved or run.
using System;
using Microsoft.UI.Windowing;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Input;
using Windows.System;

namespace Loomora.WinUI.Prototype;

public sealed partial class PlayerWindow : Window
{
    private int _step = SampleData.ResultStep;

    public PlayerWindow(ShellWindow owner)
    {
        InitializeComponent();
        Title = "Loomora: workshop";
        RootGrid.RequestedTheme = owner.Theme;
        ShellWindow.ThemeChanged += ApplyWindowTheme;
        Closed += (_, _) => ShellWindow.ThemeChanged -= ApplyWindowTheme;
        (AppWindow.Presenter as OverlappedPresenter)?.Maximize();

        AddAccelerator(VirtualKey.Space, NextStep);
        AddAccelerator(VirtualKey.Right, NextStep);
        AddAccelerator(VirtualKey.Left, PreviousStep);
        AddAccelerator(VirtualKey.Escape, Close);
        UpdateStep();
    }

    private void AddAccelerator(VirtualKey key, Action action)
    {
        KeyboardAccelerator accelerator = new KeyboardAccelerator { Key = key };
        accelerator.Invoked += (sender, args) =>
        {
            action();
            args.Handled = true;
        };
        RootGrid.KeyboardAccelerators.Add(accelerator);
    }

    // Nail shown at a step: the sample sequence, with step 124 showing its first nail (84).
    private static int NailAt(int step)
    {
        int count = SampleData.PlayerSequence.Count;
        int index = ((step - SampleData.ResultStep) % count + count) % count;
        return SampleData.PlayerSequence[index];
    }

    private void UpdateStep()
    {
        CurrentNailText.Text = "Current nail " + NailAt(_step);
        NextNailText.Text = "Next nail " + NailAt(_step + 1);
        StepText.Text = "Step " + _step + " of " + SampleData.ResultSteps;
        StepProgress.Value = _step;
        RepeatText.Text = "";
    }

    private void NextStep()
    {
        if (_step < SampleData.ResultSteps)
        {
            _step++;
            UpdateStep();
        }
    }

    private void PreviousStep()
    {
        if (_step > 1)
        {
            _step--;
            UpdateStep();
        }
    }

    private void NextButton_Click(object sender, RoutedEventArgs e) => NextStep();

    private void PreviousButton_Click(object sender, RoutedEventArgs e) => PreviousStep();

    private void RepeatButton_Click(object sender, RoutedEventArgs e)
    {
        RepeatText.Text = "Repeated: current nail " + NailAt(_step) + ", then next nail " + NailAt(_step + 1) + ".";
    }

    private void ApplyWindowTheme(ElementTheme theme) => RootGrid.RequestedTheme = theme;

    private void CloseButton_Click(object sender, RoutedEventArgs e) => Close();

    private async void LostButton_Click(object sender, RoutedEventArgs e)
    {
        bool accepted = await Notice.ConfirmAsync(RootGrid.XamlRoot,
            "Unweave: I am lost",
            "Undo the string of the last nail, then enter its number. Nothing is changed in this prototype.",
            "Continue");
        if (accepted)
        {
            NoticeBar.Message = "\"I am lost\". " + Notice.Disclaimer;
            NoticeBar.IsOpen = true;
        }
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
                ModeText.Text = "Mode: manual. Press Next step or Space to advance.";
                break;
        }
    }
}
