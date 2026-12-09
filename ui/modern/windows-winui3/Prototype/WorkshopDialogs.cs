// Dialogs of the workshop: rename a result, and the unweaving wizard of §10.3 over loomora_workshop_unweave.
using System;
using System.Collections.Generic;
using System.Linq;
using System.Threading.Tasks;
using Loomora.WinUI.Session;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Automation;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Media;

namespace Loomora.WinUI.Prototype;

internal static class WorkshopDialogs
{
    // Asks for a new name, pre-filled with the current one. Returns null when cancelled or left empty.
    public static async Task<string?> RenameAsync(XamlRoot root, string current)
    {
        TextBox box = new TextBox { Text = current, MinWidth = 320 };
        AutomationProperties.SetName(box, "New name of the result");
        AutomationProperties.SetAutomationId(box, "result-menu.new-name-box");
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

    // The unweaving wizard (§10.3), one dialog that moves from stage to stage. The nails answered go to the backend
    // (loomora_workshop_unweave). Returns the step to resume at when the user chooses Resume here, null when cancelled.
    // The spools are the spools of the project (SpoolItems), listed when the result is interleaved. The convention is the
    // winding convention of the settings (WindingConvention), used for the steps the candidates are read in.
    public static async Task<int?> UnweaveAsync(XamlRoot root, WorkshopReader reader, int currentStep, bool interleaved,
                                                IReadOnlyList<SpoolRecord> spools, int convention)
    {
        UnweaveWizard wizard = new UnweaveWizard(reader, currentStep, interleaved && spools.Count > 0, convention);
        UnweaveForm form = new UnweaveForm(wizard, spools);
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
            if (wizard.Stage == WizardStage.Done)
                return;
            args.Cancel = true;
            form.Submit(dialog);
        };
        dialog.Loaded += (sender, args) => NameButtons(dialog);
        form.Refresh(dialog);
        ContentDialogResult result = await dialog.ShowAsync();
        return result == ContentDialogResult.Primary && wizard.Stage == WizardStage.Done ? wizard.Found : null;
    }

    // The buttons of the dialog carry the scenario ids (unweave.next-button, unweave.resume-button): a ContentDialog has
    // no id of its own for its buttons, so they are named by their text once they are in the tree.
    private static void NameButtons(DependencyObject root)
    {
        int count = VisualTreeHelper.GetChildrenCount(root);
        for (int i = 0; i < count; i++)
        {
            DependencyObject child = VisualTreeHelper.GetChild(root, i);
            if (child is Button button && button.Content is string text)
            {
                if (text == "Next")
                    AutomationProperties.SetAutomationId(button, "unweave.next-button");
                else if (text == "Resume here")
                    AutomationProperties.SetAutomationId(button, "unweave.resume-button");
                else if (text == "Cancel")
                    AutomationProperties.SetAutomationId(button, "unweave.cancel-button");
            }
            NameButtons(child);
        }
    }

    private static Visibility Show(bool visible) => visible ? Visibility.Visible : Visibility.Collapsed;

    // The stages of the wizard: the spool of the last nail (interleaved results only), the nail numbers (last touched
    // first), the winding direction when still ambiguous, the step picked among the candidates, and the result.
    private enum WizardStage
    {
        Spool,
        Nail,
        Direction,
        Pick,
        Done,
    }

    // The state of the wizard. The backend decides from the nails alone (found, not found, ambiguous). When it is
    // ambiguous after three nails, the direction and the spool answered narrow the candidate steps (the same window,
    // read through loomora_workshop_describe), and the person picks one of those that are left.
    private sealed class UnweaveWizard
    {
        // Nails asked before the direction (the prototype asked three).
        public const int NailsBeforeDirection = 3;

        private readonly WorkshopReader _reader;
        private readonly int _current;
        private readonly int _convention;
        private readonly List<uint> _nails = new List<uint>();
        private List<WorkshopStep> _candidates = new List<WorkshopStep>();
        private int? _spool;

        public UnweaveWizard(WorkshopReader reader, int current, bool interleaved, int convention)
        {
            _reader = reader;
            _current = current;
            _convention = convention;
            Stage = interleaved ? WizardStage.Spool : WizardStage.Nail;
        }

        public WizardStage Stage { get; private set; }

        // The nails answered so far, last touched first.
        public int NailsEntered => _nails.Count;

        // The steps still possible after the direction: the choice of the Pick stage.
        public IReadOnlyList<WorkshopStep> Candidates => _candidates;

        // The step found (set when the stage is Done).
        public int Found { get; private set; }

        // The spool of the last nail, as an index of the project's spools. The backend takes no spool: it only narrows
        // the candidates that the direction leaves.
        public void ChooseSpool(int index)
        {
            _spool = index;
            Stage = WizardStage.Nail;
        }

        // Returns an error message when the nail is refused (the stage stays), null when it is accepted.
        public string? AnswerNail(uint nail)
        {
            _nails.Add(nail);
            UnweaveAnswer answer = _reader.Unweave((ulong)_current, _nails);
            switch (answer.Outcome)
            {
                case UnweaveOutcome.Found:
                    Finish(answer.Step);
                    return null;

                case UnweaveOutcome.Ambiguous:
                    if (_nails.Count >= NailsBeforeDirection)
                        Stage = WizardStage.Direction;
                    return null;

                case UnweaveOutcome.NotFound:
                    _nails.RemoveAt(_nails.Count - 1);
                    return _nails.Count == 0
                        ? "No step of the last 20 has this nail there. Check the number."
                        : "No step of the last 20 has these nails. Check the last number.";

                default:
                    _nails.RemoveAt(_nails.Count - 1);
                    return "The position cannot be searched on this result. Choose another step, then try again.";
            }
        }

        // The winding direction of the last move: keeps the candidates whose stored rotation is that direction (and
        // whose spool is the one chosen). Returns an error message when none is left (the stage stays), null otherwise.
        public string? AnswerDirection(bool counterclockwise)
        {
            _candidates = _reader.StepsMatching((ulong)_current, _nails, _convention)
                .Where(step => step.Counterclockwise == counterclockwise
                               && (_spool == null || step.SpoolIndex == (uint)_spool.Value))
                .ToList();
            if (_candidates.Count == 0)
                return "No step of the last 20 winds that way. Check the direction.";
            if (_candidates.Count == 1)
                Finish(_candidates[0].Step);
            else
                Stage = WizardStage.Pick;
            return null;
        }

        // The candidate the person picked.
        public void AnswerPick(int index) => Finish(_candidates[index].Step);

        private void Finish(ulong step)
        {
            Found = (int)step;
            Stage = WizardStage.Done;
        }
    }

    // The content of the wizard: one prompt and one input at a time, the notice, and the result at the end.
    private sealed class UnweaveForm
    {
        private readonly UnweaveWizard _wizard;
        private readonly RadioButtons _spoolChoice;
        private readonly NumberBox _nail;
        private readonly Border _nailFrame;
        private readonly FieldGate _gate = new FieldGate();
        private readonly RadioButtons _direction;
        private readonly RadioButtons _pick;
        private readonly TextBlock _prompt;
        private readonly TextBlock _notice;
        private readonly TextBlock _result;
        private string? _error;

        public UnweaveForm(UnweaveWizard wizard, IReadOnlyList<SpoolRecord> spools)
        {
            _wizard = wizard;

            _prompt = new TextBlock { TextWrapping = TextWrapping.Wrap };
            AutomationProperties.SetAutomationId(_prompt, "unweave.prompt-text");
            _notice = new TextBlock { TextWrapping = TextWrapping.Wrap };
            AutomationProperties.SetAutomationId(_notice, "unweave.notice-text");
            _result = new TextBlock { TextWrapping = TextWrapping.Wrap };
            AutomationProperties.SetAutomationId(_result, "unweave.result-text");

            _spoolChoice = new RadioButtons
            {
                Header = "Spool of the last nail",
                ItemsSource = spools.Select(spool => spool.Name + ", " + spool.Colour).ToList(),
            };
            AutomationProperties.SetAutomationId(_spoolChoice, "unweave.spool-group");

            _nail = new NumberBox
            {
                Header = "Nail number",
                SmallChange = 1,
                LargeChange = 10,
                Value = double.NaN,
                SpinButtonPlacementMode = NumberBoxSpinButtonPlacementMode.Compact,
            };
            AutomationProperties.SetAutomationId(_nail, "unweave.nail-number");
            _nailFrame = new Border { Style = (Style)Application.Current.Resources["FieldFrame"], Child = _nail };
            _gate.Add(_nail, _nailFrame, FieldRules.NailNumber.Problem);

            _direction = new RadioButtons
            {
                Header = "Winding direction, seen from the tip",
                ItemsSource = new[] { "Clockwise (↻)", "Counter-clockwise (↺)" },
            };
            AutomationProperties.SetAutomationId(_direction, "unweave.direction-group");

            _pick = new RadioButtons { Header = "Step you are at" };
            AutomationProperties.SetAutomationId(_pick, "unweave.pick-group");

            Panel = new StackPanel { Spacing = 12, MinWidth = 360 };
            Panel.Children.Add(_prompt);
            Panel.Children.Add(_spoolChoice);
            Panel.Children.Add(_nailFrame);
            Panel.Children.Add(_direction);
            Panel.Children.Add(_pick);
            Panel.Children.Add(_notice);
            Panel.Children.Add(_result);
        }

        public StackPanel Panel { get; }

        // Applies the answer of the current stage. A rejected answer keeps the stage and shows why.
        public void Submit(ContentDialog dialog)
        {
            _error = null;
            switch (_wizard.Stage)
            {
                case WizardStage.Spool:
                    if (_spoolChoice.SelectedIndex < 0)
                        _error = "Choose the spool of the last nail.";
                    else
                        _wizard.ChooseSpool(_spoolChoice.SelectedIndex);
                    break;

                case WizardStage.Nail:
                    if (_gate.Check() is string problem)
                        _error = problem + ".";
                    else
                    {
                        _error = _wizard.AnswerNail((uint)_nail.Value);
                        if (_error == null)
                            _nail.Value = double.NaN;
                    }
                    break;

                case WizardStage.Direction:
                    if (_direction.SelectedIndex < 0)
                        _error = "Choose the winding direction.";
                    else
                        _error = _wizard.AnswerDirection(_direction.SelectedIndex == 1);
                    break;

                case WizardStage.Pick:
                    if (_pick.SelectedIndex < 0)
                        _error = "Choose the step you are at.";
                    else
                        _wizard.AnswerPick(_pick.SelectedIndex);
                    break;
            }
            Refresh(dialog);
        }

        // Shows the inputs and the prompt of the current stage, and the result when the wizard is done.
        public void Refresh(ContentDialog dialog)
        {
            WizardStage stage = _wizard.Stage;
            _spoolChoice.Visibility = Show(stage == WizardStage.Spool);
            _nailFrame.Visibility = Show(stage == WizardStage.Nail);
            _direction.Visibility = Show(stage == WizardStage.Direction);
            _pick.Visibility = Show(stage == WizardStage.Pick);
            if (stage == WizardStage.Pick && _pick.ItemsSource == null)
                _pick.ItemsSource = _wizard.Candidates.Select(Describe).ToList();
            _result.Visibility = Show(stage == WizardStage.Done);
            _prompt.Text = PromptOf(stage);
            _notice.Text = _error ?? string.Empty;
            if (stage == WizardStage.Done)
                _result.Text = "Position found: step " + _wizard.Found + ".";
            dialog.PrimaryButtonText = stage == WizardStage.Done ? "Resume here" : "Next";
            NameButtons(dialog);
        }

        // A candidate of the Pick stage: its step, its nail and the stored direction.
        private static string Describe(WorkshopStep step) =>
            "Step " + step.Step + ", nail " + step.Nail + ", " + (step.Counterclockwise ? "counter-clockwise (↺)" : "clockwise (↻)");

        private string PromptOf(WizardStage stage)
        {
            switch (stage)
            {
                case WizardStage.Spool:
                    return "This result is wound with several spools. Which spool was the last nail wound with?";
                case WizardStage.Nail:
                    if (_wizard.NailsEntered == 0)
                        return "Undo the string of the last nail touched, then enter its number.";
                    if (_wizard.NailsEntered == 1)
                        return "This nail appears more than once in the last 20 steps. Undo the string of the nail touched before it, then enter its number.";
                    return "Still more than one step matches. Undo the string of the third nail back, then enter its number.";
                case WizardStage.Direction:
                    return "Still ambiguous after three nails. Which way is the thread winding?";
                case WizardStage.Pick:
                    return "Several steps still match. Choose the step you are at.";
                default:
                    return string.Empty;
            }
        }
    }
}
