// The position of the layout on the support (T030, T033; FR-008 to FR-012): the x and y boxes, the check of each value by
// loomora_composition_fit_check (through JobsEntry.CheckFitAsync), the move to the centre on a choice (animated only when the
// Windows animation effects are on), and the stage's drag and keys, whose results come through the stage's events. The
// offset is kept as the stage draws it: X to the right, Y down, the sign the layout editor gives the nails stored in the
// project, so the stored offset and the nails are added with the same sign and no conversion is needed.
using System;
using System.Globalization;
using Loomora.WinUI.Session;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Windows.UI.ViewManagement;

namespace Loomora.WinUI.Prototype.Pages;

public sealed partial class CompositionPage
{
    private const string NotChecked = "The position cannot be checked yet. Choose the nail layout again.";
    private const string NotStored = "A position other than the stored one cannot be checked yet.";

    // The move to the centre: the number of steps and the time of each one (about 0.2 s), and the easing of the steps.
    private const int AnimationSteps = 12;
    private static readonly TimeSpan AnimationStep = TimeSpan.FromMilliseconds(16);

    // The position of the layout in mm from the centre of the support: the last value the check accepted (or the centre).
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

    private void XBox_ValueChanged(NumberBox sender, NumberBoxValueChangedEventArgs args) =>
        ChangePosition(horizontal: true, args.NewValue);

    private void YBox_ValueChanged(NumberBox sender, NumberBoxValueChangedEventArgs args) =>
        ChangePosition(horizontal: false, args.NewValue);

    // A typed value (FR-009, FR-012): a value that is not a number keeps the previous one, with a message that names the
    // field. A number is rounded to 0.1 mm and checked by the backend before it is accepted; a refusal keeps the last valid
    // position and says why (FR-011).
    private void ChangePosition(bool horizontal, double value)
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
        (double X, double Y) candidate = horizontal ? (rounded, _offset.Y) : (_offset.X, rounded);
        CompositionFitAnswer fit = CheckPosition(candidate.X, candidate.Y);
        if (!fit.Fits)
        {
            _status = RefusalText(fit.Message);
            ShowOffset();
            ApplyState();
            return;
        }
        _offset = candidate;
        _status = string.Empty;
        ShowOffset();
        ApplyState();
    }

    // The check of a position, as the boxes and the stage ask for it: the backend's answer for the chosen layout at (x, y), in
    // mm. It is a native call of about a millisecond, made synchronously; the editor was opened when the layout was chosen
    // (ShowLayoutAsync), so the call never waits on the UI thread. A position the project cannot check is refused. The backend
    // checks only the offset stored with the layout: any other position is refused until it can be stored and checked.
    private CompositionFitAnswer CheckPosition(double x, double y)
    {
        FrameInfo? frame = FrameChosen;
        LayoutInfo? layout = LayoutChosen;
        if (frame == null || layout == null)
            return new CompositionFitAnswer(true, string.Empty, string.Empty);
        if (Session.EditorHandle == 0)
            return new CompositionFitAnswer(false, string.Empty, NotChecked);
        if (x != layout.Offset.X || y != layout.Offset.Y)
            return new CompositionFitAnswer(false, string.Empty, NotStored);
        return JobsEntry.CheckFitAsync(Session, frame.Id, layout.Id).GetAwaiter().GetResult();
    }

    // The stage refused a drag (or a key) that would leave a nail outside the support: the layout keeps its last valid position.
    private void Stage_MoveRefused(object? sender, string message)
    {
        // Only the state line changes: a refusal can come on each move of a drag, so the controls are not set again.
        _status = RefusalText(message);
        ShowStatusLine();
    }

    // The stage committed a drag or a nudge that the check accepted: the boxes show the same value (FR-010).
    private void Stage_LayoutOffsetCommitted(object? sender, (double X, double Y) offset)
    {
        _offset = offset;
        _status = string.Empty;
        ShowOffset();
        ApplyState();
    }

    // The move to the centre on the choice of a layout (T033, FR-008): the position becomes x 0.0 and y 0.0 mm. It animates
    // only when the Windows animation effects are on (FR-041); otherwise it is at once. The centre is checked too: a refusal
    // names the nail that would leave the support, and the layout stays at the centre.
    private void MoveToCentre()
    {
        (double X, double Y) from = _offset;
        _offset = (0, 0);
        StopAnimation();
        if ((from.X == 0 && from.Y == 0) || !AnimationsEnabled())
        {
            ShowOffset();
        }
        else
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
        CompositionFitAnswer fit = CheckPosition(0, 0);
        _status = fit.Fits ? string.Empty : fit.Message;
        ApplyState();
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
