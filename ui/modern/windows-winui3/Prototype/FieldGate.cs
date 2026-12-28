// The number fields of a page, each with the check its value must pass before the value is taken. A field that holds a value
// out of range gets a frame in the error colour (the FieldFrame style of App.xaml) and its message as its help text. The box
// has no bound of its own: nothing is clamped, the check decides, so a value out of range stays visible and flagged.
using System;
using System.Collections.Generic;
using System.Globalization;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Automation;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Media;
using Windows.System;

namespace Loomora.WinUI.Prototype;

internal sealed class FieldGate
{
    private sealed record CheckedField(NumberBox Box, Border Frame, Func<double, string?> Check, Func<bool>? Shown);

    private readonly List<CheckedField> _fields = new List<CheckedField>();

    // The key that commits a typed value. A field also commits when it loses focus, but not on each keystroke.
    public static bool IsCommitKey(VirtualKey key) => key == VirtualKey.Enter;

    // The number that a typed text stands for, or NaN when the text is not a number (an empty text included). NaN is refused by the
    // field check ("must be a number"), so a text that is not a number is never stored.
    internal static double TypedValue(string text)
    {
        return double.TryParse(text, NumberStyles.Float | NumberStyles.AllowThousands, CultureInfo.CurrentCulture, out double typed)
            ? typed
            : double.NaN;
    }

    // Takes the text typed in a number box into its Value, as its commit does. A value that changes is set, a text that is not a
    // number sets NaN. A collapsed box keeps its Value: nobody types in it, and its Text stays empty until it is first shown.
    internal static void TakeTypedText(NumberBox box)
    {
        if (IsCollapsed(box))
            return;
        double typed = TypedValue(box.Text);
        if (!typed.Equals(box.Value))
            box.Value = typed;
    }

    // Adds a field. Check returns the message for a value the field does not take, or null. Shown tells whether the field is
    // on the page now (a field of a hidden panel is not checked); by default a field is shown when its frame and box are.
    public void Add(NumberBox box, Border frame, Func<double, string?> check, Func<bool>? shown = null)
    {
        box.Minimum = -double.MaxValue;
        box.Maximum = double.MaxValue;
        _fields.Add(new CheckedField(box, frame, check, shown));
        box.ValueChanged += (sender, args) => Check();
    }

    // Checks each shown field, frames it, and returns the message of the first field in error (in the order of Add), or null when
    // every shown field takes its value. An action of the page refuses while the result is not null.
    public string? Check()
    {
        string? first = null;
        foreach (CheckedField field in _fields)
        {
            bool shown = field.Shown != null ? field.Shown() : IsShown(field.Box, field.Frame);
            string? problem = shown ? field.Check(field.Box.Value) : null;
            Mark(field.Box, field.Frame, problem);
            first ??= problem;
        }
        return first;
    }

    // True when the element or one of its ancestors is collapsed.
    private static bool IsCollapsed(DependencyObject element)
    {
        for (DependencyObject? node = element; node != null; node = VisualTreeHelper.GetParent(node))
        {
            if (node is UIElement { Visibility: Visibility.Collapsed })
                return true;
        }
        return false;
    }

    private static bool IsShown(NumberBox box, Border frame)
    {
        return box.Visibility == Visibility.Visible && frame.Visibility == Visibility.Visible;
    }

    // Frames the field in the error colour with the message as its help text. A field that takes its value has neither. A disabled
    // field keeps the reason its page gave it as its help text (a run in progress), so only its frame is set.
    internal static void Mark(NumberBox box, Border frame, string? problem)
    {
        frame.BorderBrush = problem == null ? null : (Brush)Application.Current.Resources["SystemFillColorCriticalBrush"];
        if (!box.IsEnabled)
            return;
        AutomationProperties.SetHelpText(box, problem ?? string.Empty);
        ToolTipService.SetToolTip(box, problem);
    }
}
