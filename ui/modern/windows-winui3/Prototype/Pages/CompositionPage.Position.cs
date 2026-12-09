// The position of the layout on the support (FR-008 to FR-012): the x and y boxes and the stage's drag and keys propose a
// position. The check (loomora_composition_fit_check, through JobsEntry.CheckOffset) accepts it, then the session stores it on
// the layout (LayoutStore.SetOffset); a refusal of either keeps the stored position. The move to the centre on a choice of
// layout is such a move too, animated only when the Windows animation effects are on. The offset is kept as the stage draws
// it: X to the right, Y down, the sign the layout editor gives the nails stored in the project, so the stored offset and the
// nails are added with the same sign and no conversion is needed.
using System;
using System.Globalization;
using System.Threading.Tasks;
using Loomora.WinUI.Session;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Windows.UI.ViewManagement;

namespace Loomora.WinUI.Prototype.Pages;

public sealed partial class CompositionPage
{
    private const string NotChecked = "The position cannot be checked yet. Choose the nail layout again.";

    // The move to the centre: the number of steps and the time of each one (about 0.2 s), and the easing of the steps.
    private const int AnimationSteps = 12;
    private static readonly TimeSpan AnimationStep = TimeSpan.FromMilliseconds(16);

    // The position of the layout in mm from the centre of the support: the offset stored with the layout, as the page shows it.
    // A move in progress changes the stage's drawing only, until it is accepted.
    private (double X, double Y) _offset;

    // The move in progress, when one runs (null otherwise).
    private DispatcherTimer? _animation;

    // The stage's offset is the page's offset: the boxes and the stage are set together, without an event.
    private void ShowOffset()
    {
        Quietly(() =>
        {
            XBox.Value = _offset.X;
            YBox.Value = _offset.Y;
        });
        Stage.LayoutOffsetMm = _offset;
    }

    // The position fields: a value that is not a number is flagged, and the previous position is kept (ChangePositionAsync).
    private void RegisterFields()
    {
        _gate.Add(XBox, XFrame, FieldRules.Offset("x (mm)").Problem);
        _gate.Add(YBox, YFrame, FieldRules.Offset("y (mm)").Problem);
        _gate.Add(ImageXBox, ImageXFrame, FieldRules.Offset("Image x (mm)").Problem);
        _gate.Add(ImageYBox, ImageYFrame, FieldRules.Offset("Image y (mm)").Problem);
    }

    private async void XBox_ValueChanged(NumberBox sender, NumberBoxValueChangedEventArgs args) =>
        await ChangePositionAsync(horizontal: true, args.NewValue);

    private async void YBox_ValueChanged(NumberBox sender, NumberBoxValueChangedEventArgs args) =>
        await ChangePositionAsync(horizontal: false, args.NewValue);

    // A typed value (FR-009, FR-012): a value that is not a number keeps the previous one, with a message that names the
    // field. A number is rounded to 0.1 mm and proposed as a move (AcceptAsync).
    private async Task ChangePositionAsync(bool horizontal, double value)
    {
        if (_loading)
            return;
        StopAnimation();
        if (!double.IsFinite(value))
        {
            string field = horizontal ? "x" : "y";
            _status = field + " must be a number in millimetres. The value stays at " + Mm(horizontal ? _offset.X : _offset.Y) + ".";
            ShowOffset();
            ApplyState();
            return;
        }
        double rounded = Math.Round(value, 1, MidpointRounding.AwayFromZero);
        await AcceptAsync(horizontal ? (rounded, _offset.Y) : (_offset.X, rounded));
    }

    // Accepts a position of the chosen layout: the check passes, then the session stores it on the layout (FR-010). A refusal
    // of the check or of the store keeps the stored position, which the boxes and the stage show again (FR-011). Returns
    // whether the position is stored.
    private async Task<bool> AcceptAsync((double X, double Y) candidate)
    {
        LayoutInfo? layout = LayoutChosen;
        if (layout == null)
            return false;
        if (candidate == _offset)
        {
            _status = string.Empty;
            ShowOffset();
            ApplyState();
            return true;
        }
        CompositionFitAnswer fit = CheckPosition(candidate.X, candidate.Y);
        if (!fit.Fits)
        {
            Refuse(fit.Message);
            return false;
        }
        SessionResult stored = await new LayoutStore(Session).SetOffset(layout.Id, candidate.X, candidate.Y);
        if (!stored.Succeeded)
        {
            Refuse(stored.Reason);
            return false;
        }
        _offset = candidate;
        _status = string.Empty;
        ShowOffset();
        ApplyState();
        return true;
    }

    // Shows why a position is not accepted, and puts the controls back on the stored position.
    private void Refuse(string message)
    {
        _status = RefusalText(message);
        ShowOffset();
        ApplyState();
    }

    // The check of a candidate position, as the boxes and the stage ask for it: the backend's answer for the chosen layout at
    // (x, y), in mm, the stored position being `_offset`. It is synchronous (the stage asks on each move); the editor was opened
    // when the layout was chosen (ShowLayoutAsync), so the call never waits on the UI thread. A position the project cannot
    // check is refused.
    private CompositionFitAnswer CheckPosition(double x, double y)
    {
        LayoutInfo? layout = LayoutChosen;
        if (layout == null)
            return new CompositionFitAnswer(false, string.Empty, ChooseLayoutFirst);
        if (Session.EditorHandle == 0)
            return new CompositionFitAnswer(false, string.Empty, NotChecked);
        return JobsEntry.CheckOffset(Session, layout.Frame, layout.Id, _offset, (x, y));
    }

    // The stage refused a drag (or a key) that would leave a nail outside the support: the layout keeps its stored position.
    private void Stage_MoveRefused(object? sender, string message)
    {
        // Only the state line changes: a refusal can come on each move of a drag, so the controls are not set again.
        _status = RefusalText(message);
        ShowStatusLine();
    }

    // The stage committed a drag or a nudge that the check accepted: the position is stored, then the boxes show it.
    private async void Stage_LayoutOffsetCommitted(object? sender, (double X, double Y) offset) => await AcceptAsync(offset);

    // The move to the centre on the choice of a layout (FR-008): the position becomes x 0.0 and y 0.0 mm, accepted as a move.
    // It animates only when the Windows animation effects are on (FR-041). The check runs before the animation starts: a
    // refusal names the nail that would leave the support, and the layout keeps its stored position.
    private async Task CentreAsync()
    {
        (double X, double Y) from = _offset;
        if (AnimationsEnabled() && (from.X != 0 || from.Y != 0) && CheckPosition(0, 0).Fits)
            StartAnimation(from);
        await AcceptAsync((0, 0));
    }

    // Moves the stage from `from` to the centre in AnimationSteps steps; the last one shows the stored position.
    private void StartAnimation((double X, double Y) from)
    {
        int step = 0;
        var timer = new DispatcherTimer { Interval = AnimationStep };
        timer.Tick += (sender, args) =>
        {
            step++;
            if (step >= AnimationSteps)
            {
                StopAnimation();
                ShowOffset();
                return;
            }
            double remaining = 1 - Ease(step / (double)AnimationSteps);
            Stage.LayoutOffsetMm = (from.X * remaining, from.Y * remaining);
        };
        _animation = timer;
        timer.Start();
    }

    private void StopAnimation()
    {
        _animation?.Stop();
        _animation = null;
    }

    private static double Ease(double t) => 1 - Math.Pow(1 - t, 3);

    // The Windows setting "Show animations in Windows" (FR-041). When it cannot be read, the move is not animated.
    private static bool AnimationsEnabled()
    {
        try
        {
            return new UISettings().AnimationsEnabled;
        }
        catch (Exception)
        {
            return false;
        }
    }

    // A millimetre value as the copy writes it: one decimal, and the minus sign as U+2212 (contracts/ui-composition.md).
    private static string Mm(double value) =>
        value.ToString("0.0", CultureInfo.InvariantCulture).Replace('-', '−');

    // The message of a refused position: the backend's reason, then the position the layout keeps (FR-011).
    private string RefusalText(string message) =>
        "Move refused. " + message.Trim() + " The layout stays at x " + Mm(_offset.X) + " mm, y " + Mm(_offset.Y) + " mm.";
}
