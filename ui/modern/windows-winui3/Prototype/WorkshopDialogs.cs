// Dialogs of the workshop: rename a result, and the unweaving wizard of §10.3.
using System;
using System.Collections.Generic;
using System.Linq;
using System.Threading.Tasks;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Automation;
using Microsoft.UI.Xaml.Controls;

namespace Loomora.WinUI.Prototype;

internal static class WorkshopDialogs
{
    // Asks for a new name, pre-filled with the current one. Returns null when cancelled or left empty.
    public static async Task<string?> RenameAsync(XamlRoot root, string current)
    {
        TextBox box = new TextBox { Text = current, MinWidth = 320 };
        AutomationProperties.SetName(box, "New name of the result");
        ContentDialog dialog = new ContentDialog
        {
            XamlRoot = root,
            Title = "Rename the result",
            Content = box,
            PrimaryButtonText = "Rename",
            CloseButtonText = "Cancel",
            DefaultButton = ContentDialogButton.Primary,
        };
        ContentDialogResult result = await dialog.ShowAsync();
        if (result != ContentDialogResult.Primary)
            return null;
        string name = box.Text.Trim();
        return name.Length == 0 ? null : name;
    }

    // The unweaving wizard (§10.3), one dialog that moves from stage to stage. Returns the step to resume at when
    // the user chooses Resume here, null when cancelled.
    public static async Task<int?> UnweaveAsync(XamlRoot root, int currentStep, bool interleaved, IReadOnlyList<SpoolRow> spools)
    {
        UnweaveForm form = new UnweaveForm(new UnweaveSession(currentStep, interleaved), spools);
        ContentDialog dialog = new ContentDialog
        {
            XamlRoot = root,
            Title = "Unweave: I am lost",
            Content = form.Panel,
            PrimaryButtonText = "Next",
            CloseButtonText = "Cancel",
            DefaultButton = ContentDialogButton.Primary,
        };
        dialog.PrimaryButtonClick += (sender, args) =>
        {
            // On the last stage, Resume here closes the dialog; before it, the click only moves on.
            if (form.Session.Stage == UnweaveStage.Done)
                return;
            args.Cancel = true;
            form.Submit(dialog);
        };
        form.Refresh(dialog);
        ContentDialogResult result = await dialog.ShowAsync();
        return result == ContentDialogResult.Primary && form.Session.Stage == UnweaveStage.Done
            ? form.Session.SafeResume
            : null;
    }

    // The content of the wizard: one prompt and one input at a time, the notice, and the result at the end.
    private sealed class UnweaveForm
    {
        private readonly IReadOnlyList<SpoolRow> _spools;
        private readonly RadioButtons _spoolChoice;
        private readonly NumberBox _nail;
        private readonly RadioButtons _direction;
        private readonly TextBlock _prompt;
        private readonly TextBlock _notice;
        private readonly TextBlock _result;
        private string? _error;

        public UnweaveForm(UnweaveSession session, IReadOnlyList<SpoolRow> spools)
        {
            Session = session;
            _spools = spools;

            _prompt = new TextBlock { TextWrapping = TextWrapping.Wrap };
            _notice = new TextBlock { TextWrapping = TextWrapping.Wrap };
            _result = new TextBlock { TextWrapping = TextWrapping.Wrap };

            _spoolChoice = new RadioButtons
            {
                Header = "Spool of the last nail",
                ItemsSource = spools.Select(spool => spool.Name + ", " + spool.Colour).ToList(),
            };

            _nail = new NumberBox
            {
                Header = "Nail number",
                Minimum = 1,
                Maximum = WorkshopSample.NailCount,
                SmallChange = 1,
                LargeChange = 10,
                Value = double.NaN,
                SpinButtonPlacementMode = NumberBoxSpinButtonPlacementMode.Compact,
            };

            _direction = new RadioButtons
            {
                Header = "Winding direction, seen from the tip",
                ItemsSource = new[] { "Clockwise (↻)", "Counter-clockwise (↺)" },
            };

            Panel = new StackPanel { Spacing = 12, MinWidth = 360 };
            Panel.Children.Add(_prompt);
            Panel.Children.Add(_spoolChoice);
            Panel.Children.Add(_nail);
            Panel.Children.Add(_direction);
            Panel.Children.Add(_notice);
            Panel.Children.Add(_result);
        }

        public StackPanel Panel { get; }

        public UnweaveSession Session { get; }

        // Applies the answer of the current stage. A rejected answer keeps the stage and shows why.
        public void Submit(ContentDialog dialog)
        {
            _error = null;
            switch (Session.Stage)
            {
                case UnweaveStage.Spool:
                    if (_spoolChoice.SelectedIndex < 0)
                        _error = "Choose the spool of the last nail.";
                    else
                        Session.ChooseSpool(_spools[_spoolChoice.SelectedIndex].Colour);
                    break;

                case UnweaveStage.Nail:
                    if (double.IsNaN(_nail.Value))
                        _error = "Enter the nail number.";
                    else if (_nail.Value != Math.Floor(_nail.Value))
                        _error = "Enter a whole nail number.";
                    else
                    {
                        _error = Session.AnswerNail((int)_nail.Value);
                        if (_error == null)
                            _nail.Value = double.NaN;
                    }
                    break;

                case UnweaveStage.Direction:
                    if (_direction.SelectedIndex < 0)
                        _error = "Choose the winding direction.";
                    else
                        _error = Session.AnswerDirection(_direction.SelectedIndex == 0);
                    break;
            }
            Refresh(dialog);
        }

        // Shows the inputs and the prompt of the current stage, and the result when the wizard is done.
        public void Refresh(ContentDialog dialog)
        {
            UnweaveStage stage = Session.Stage;
            _spoolChoice.Visibility = stage == UnweaveStage.Spool ? Visibility.Visible : Visibility.Collapsed;
            _nail.Visibility = stage == UnweaveStage.Nail ? Visibility.Visible : Visibility.Collapsed;
            _direction.Visibility = stage == UnweaveStage.Direction ? Visibility.Visible : Visibility.Collapsed;
            _result.Visibility = stage == UnweaveStage.Done ? Visibility.Visible : Visibility.Collapsed;
            _prompt.Text = PromptOf(stage);
            _notice.Text = _error ?? Session.Warning ?? string.Empty;
            if (stage == UnweaveStage.Done)
                _result.Text = ResultText();
            dialog.PrimaryButtonText = stage == UnweaveStage.Done ? "Resume here" : "Next";
        }

        private string PromptOf(UnweaveStage stage)
        {
            switch (stage)
            {
                case UnweaveStage.Spool:
                    return "This result is wound with several spools. Which spool was the last nail wound with?";
                case UnweaveStage.Nail:
                    if (Session.NailsEntered == 0)
                        return "Undo the string of the last nail touched, then enter its number.";
                    if (Session.NailsEntered == 1)
                        return "This nail appears more than once in the last 20 steps. Undo the string of the nail touched before it, then enter its number.";
                    return "Still more than one step matches. Undo the string of the third nail back, then enter its number.";
                case UnweaveStage.Direction:
                    return "Still ambiguous after three nails. Which way is the thread winding?";
                default:
                    return string.Empty;
            }
        }

        private string ResultText()
        {
            int current = Session.CurrentStep;
            int resume = Session.SafeResume;
            int back = Session.BackSteps;
            string position = Session.Found
                ? "Position found: step " + resume + "."
                : "Position not found: " + Session.Candidates.Count + " steps of the last 20 still match. Going back keeps every nail in order; some nails may be repeated.";
            return position + "\nSafe resume at step " + current + " − " + back + " = " + resume + ".";
        }
    }
}
