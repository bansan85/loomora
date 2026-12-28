// Finds controls by AutomationProperties.AutomationId and acts on them, or reads them back,
// through their automation peers only (invoke, value, toggle, selection). The runner never sets
// a value any other way (contracts/ui-test-mode.md, Rules). Every member must run on the UI
// thread.
using System;
using System.Collections.Generic;
using System.Text.Json;
using System.Threading.Tasks;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Automation;
using Microsoft.UI.Xaml.Automation.Peers;
using Microsoft.UI.Xaml.Automation.Provider;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Media;

namespace Loomora.WinUI.UiTest;

// What a peer refused or could not do: the runner turns it into a FAIL line.
internal sealed class PeerException : Exception
{
    internal PeerException(string message) : base(message)
    {
    }
}

internal static class Peers
{
    // The first element of the tree below `root` (root included) with this automation id.
    internal static FrameworkElement? Find(DependencyObject root, string automationId)
    {
        if (root is FrameworkElement element &&
            AutomationProperties.GetAutomationId(element) == automationId)
            return element;
        int count = VisualTreeHelper.GetChildrenCount(root);
        for (int i = 0; i < count; i++)
        {
            FrameworkElement? found = Find(VisualTreeHelper.GetChild(root, i), automationId);
            if (found != null)
                return found;
        }
        return null;
    }

    // True when the element and each of its ancestors is Visible: a collapsed element stays in the visual tree but is
    // not in the UI Automation tree.
    internal static bool IsShown(FrameworkElement element)
    {
        for (DependencyObject? node = element; node != null; node = VisualTreeHelper.GetParent(node))
        {
            if (node is UIElement { Visibility: Visibility.Collapsed })
                return false;
        }
        return true;
    }

    // Every element that has an automation id, in tree order (for the a11y-names scenario).
    internal static void CollectWithIds(DependencyObject root, List<FrameworkElement> into)
    {
        if (root is FrameworkElement element &&
            AutomationProperties.GetAutomationId(element).Length != 0)
            into.Add(element);
        int count = VisualTreeHelper.GetChildrenCount(root);
        for (int i = 0; i < count; i++)
            CollectWithIds(VisualTreeHelper.GetChild(root, i), into);
    }

    internal static AutomationPeer PeerOf(FrameworkElement element)
    {
        AutomationPeer? peer = FrameworkElementAutomationPeer.CreatePeerForElement(element);
        if (peer == null)
            throw new PeerException("no automation peer");
        return peer;
    }

    // The pattern provider of a kind, as the peer gives it.
    // A peer that implements the provider interface itself (a combo box peer is a value provider
    // although GetPattern(Value) answers null) is the provider.
    private static T? Pattern<T>(AutomationPeer peer, PatternInterface kind) where T : class =>
        peer.GetPattern(kind) as T ?? (kind == PatternInterface.Value ? peer as T : null);

    // A text box has no managed value provider in this runtime (see UiaClient.cs): its Value pattern
    // is the one the UI Automation client API shows for the same control.
    private static bool UsesUiaValue(FrameworkElement element) =>
        element is TextBox && Pattern<IValueProvider>(PeerOf(element), PatternInterface.Value) == null;

    internal static bool IsEnabled(FrameworkElement element) => PeerOf(element).IsEnabled();

    // The accessible name a screen reader reads (FR-040: every working control has one).
    internal static string Name(FrameworkElement element) => PeerOf(element).GetName();

    // For a failure message: what the control and its peer are.
    internal static string Describe(FrameworkElement element)
    {
        AutomationPeer peer = PeerOf(element);
        var patterns = new List<string>();
        foreach (PatternInterface kind in Enum.GetValues<PatternInterface>())
        {
            try
            {
                if (peer.GetPattern(kind) != null)
                    patterns.Add(kind.ToString());
            }
            catch (Exception)
            {
                // a pattern the peer cannot answer is not listed
            }
        }
        return element.GetType().Name + " with peer " + peer.GetType().Name + " (patterns: " +
               string.Join(", ", patterns) + "; peer is a value provider: " + (peer is IValueProvider) + ", range: " + (peer is IRangeValueProvider) + ")";
    }

    internal static string HelpText(FrameworkElement element) => PeerOf(element).GetHelpText();

    private static AutomationPeer EnabledPeer(FrameworkElement element)
    {
        AutomationPeer peer = PeerOf(element);
        if (!peer.IsEnabled())
            throw new PeerException("the control is disabled");
        return peer;
    }

    // Press a button. Refused, with the reason, when the control is disabled or has no invoke peer.
    internal static void Invoke(FrameworkElement element)
    {
        AutomationPeer peer = EnabledPeer(element);
        if (Pattern<IInvokeProvider>(peer, PatternInterface.Invoke) is { } provider)
        {
            provider.Invoke();
            return;
        }
        // An expander has no invoke peer: invoking it flips it open or closed.
        IExpandCollapseProvider expander = Pattern<IExpandCollapseProvider>(peer, PatternInterface.ExpandCollapse)
                                           ?? throw new PeerException("the control has no invoke peer");
        if (expander.ExpandCollapseState == ExpandCollapseState.Collapsed)
            expander.Expand();
        else
            expander.Collapse();
    }

    // Type into a text box or set an editable value: the value peer (a text box: through the UI
    // Automation client), or the range-value peer of a number box (the value is a number).
    internal static async Task SetValueAsync(FrameworkElement element, string value)
    {
        AutomationPeer peer = EnabledPeer(element);
        if (UsesUiaValue(element))
        {
            await UiaClient.SetAsync(AutomationProperties.GetAutomationId(element), value);
            return;
        }
        // An editable combo box chooses the item of this name, else it takes the value as the typed text.
        if (element is ComboBox { IsEditable: true } editable)
        {
            try
            {
                await SelectByNameAsync(editable, value);
            }
            catch (PeerException)
            {
                editable.Text = value;
            }
            return;
        }
        if (Pattern<IValueProvider>(peer, PatternInterface.Value) is { } provider)
        {
            if (provider.IsReadOnly)
                throw new PeerException("the value is read-only");
            provider.SetValue(value);
            return;
        }
        IRangeValueProvider range = Pattern<IRangeValueProvider>(peer, PatternInterface.RangeValue)
                                    ?? throw new PeerException("the control has no value peer");
        if (range.IsReadOnly)
            throw new PeerException("the value is read-only");
        // An empty value is a box the person cleared: the box then holds NaN, the value of no number (the empty text).
        if (value.Length == 0)
        {
            range.SetValue(double.NaN);
            return;
        }
        if (!double.TryParse(value, System.Globalization.NumberStyles.Float,
                             System.Globalization.CultureInfo.InvariantCulture, out double number))
            throw new PeerException("\"" + value + "\" is not a number");
        range.SetValue(number);
    }

    // Bring a toggle to the wanted state (an indeterminate state is not asked for).
    internal static void SetToggle(FrameworkElement element, bool on)
    {
        IToggleProvider provider = Pattern<IToggleProvider>(EnabledPeer(element), PatternInterface.Toggle)
                                   ?? throw new PeerException("the control has no toggle peer");
        // At most three toggles cover the three states of a tri-state control.
        for (int i = 0; i < 3 && (provider.ToggleState == ToggleState.On) != on; i++)
            provider.Toggle();
        if ((provider.ToggleState == ToggleState.On) != on)
            throw new PeerException("the toggle did not reach the state " + (on ? "on" : "off"));
    }

    // Select a radio button or a list item (selection-item peer).
    internal static void Select(FrameworkElement element)
    {
        ISelectionItemProvider provider =
            Pattern<ISelectionItemProvider>(EnabledPeer(element), PatternInterface.SelectionItem)
            ?? throw new PeerException("the control has no selection peer");
        provider.Select();
    }

    private const int UiaElementNotEnabled = unchecked((int)0x80040200);

    // Choose the item of a selection container (combo box, list) whose name is `itemName`. The items
    // of a closed combo box have no peers yet: the box is expanded through its expand-collapse peer,
    // the item is chosen, and the box is collapsed again.
    internal static async Task SelectByNameAsync(FrameworkElement container, string itemName)
    {
        AutomationPeer peer = EnabledPeer(container);
        // A list whose rows open what they show when clicked (IsItemClickEnabled) is driven by the click of the row,
        // as a person does: a selection of the row that is already selected would change nothing and open nothing.
        bool click = container is ListViewBase { IsItemClickEnabled: true };
        IExpandCollapseProvider? expander = null;
        try
        {
            Action? item = FindItem(peer, itemName, click);
            if (item == null && Pattern<IExpandCollapseProvider>(peer, PatternInterface.ExpandCollapse) is { } expandable)
            {
                // Expand throws on a box that has no layout yet: wait, bounded, until it has its items and a size.
                if (!await PollAsync(() => IsLaidOut(container)))
                    throw new PeerException("the box is not laid out with its items: " +
                                            (container as ItemsControl)?.Items.Count + " items, size " +
                                            container.ActualWidth + " by " + container.ActualHeight);
                expander = expandable;
                expandable.Expand();
                for (int i = 0; i < 40 && item == null; i++)
                {
                    await Task.Delay(50);
                    item = FindItem(peer, itemName, click);
                    // A box that was shown a moment ago (a panel switched by the previous step) can ignore the first
                    // Expand before its first layout: ask again while it is still closed.
                    if (item == null && i % 8 == 7 && expandable.ExpandCollapseState == ExpandCollapseState.Collapsed)
                        expandable.Expand();
                }
            }
            // A list is refilled a moment after the page that edits its items saved one: wait for the row.
            for (int i = 0; i < 40 && item == null && expander == null; i++)
            {
                await Task.Delay(50);
                item = FindItem(peer, itemName, click);
            }
            if (item == null)
                throw new PeerException("no item named \"" + itemName + "\" (items: " + ItemNames(peer) + ")");
            try
            {
                item();
            }
            // A disabled item refuses the selection with this UI Automation error: the step fails, the run goes on.
            catch (Exception e) when (e.HResult == UiaElementNotEnabled)
            {
                throw new PeerException("the item \"" + itemName + "\" is disabled");
            }
        }
        finally
        {
            expander?.Collapse();
        }
    }

    // Polls `ready` every 50 ms, for 2 s at most. Returns whether it holds at the end.
    private static async Task<bool> PollAsync(Func<bool> ready)
    {
        for (int i = 0; i < 40 && !ready(); i++)
            await Task.Delay(50);
        return ready();
    }

    // A box that has its items and a size: a panel shown by the previous step gets its layout on the next pass.
    private static bool IsLaidOut(FrameworkElement box) =>
        box is ItemsControl { Items.Count: > 0 } && box.ActualWidth > 0 && box.ActualHeight > 0;

    private static string ItemNames(AutomationPeer container)
    {
        var names = new List<string>();
        IList<AutomationPeer>? children = container.GetChildren();
        if (children != null)
        {
            foreach (AutomationPeer child in children)
                names.Add("\"" + child.GetName() + "\"");
        }
        return names.Count == 0 ? "none" : string.Join(", ", names);
    }

    // The choice of the item peer named `itemName` among the children of the container peer (a combo box lists
    // them once it is expanded): its selection peer, or, for a row of a list that opens what it shows when clicked
    // (a ListView with SelectionMode None and ItemClick, so no selection peer), its invoke peer.
    private static Action? FindItem(AutomationPeer container, string itemName, bool click)
    {
        IList<AutomationPeer>? children = container.GetChildren();
        if (children != null)
        {
            foreach (AutomationPeer child in children)
            {
                if (child.GetName() != itemName)
                    continue;
                if (click && Pattern<IInvokeProvider>(child, PatternInterface.Invoke) is { } clicked)
                    return clicked.Invoke;
                if (Pattern<ISelectionItemProvider>(child, PatternInterface.SelectionItem) is { } item)
                    return item.Select;
                if (Pattern<IInvokeProvider>(child, PatternInterface.Invoke) is { } row)
                    return row.Invoke;
            }
        }
        return null;
    }

    internal static bool SupportsToggle(FrameworkElement element) =>
        Pattern<IToggleProvider>(PeerOf(element), PatternInterface.Toggle) != null;

    // A value peer that accepts typing (a combo box that is not editable has one that does not):
    // a text box, a number box, an editable combo box. A read-only one is refused when it is set.
    internal static bool CanSetValue(FrameworkElement element)
    {
        if (UsesUiaValue(element))
            return true;
        AutomationPeer peer = PeerOf(element);
        return Pattern<IValueProvider>(peer, PatternInterface.Value) is { IsReadOnly: false } ||
               Pattern<IRangeValueProvider>(peer, PatternInterface.RangeValue) != null;
    }

    internal static bool SupportsSelectionItem(FrameworkElement element) =>
        Pattern<ISelectionItemProvider>(PeerOf(element), PatternInterface.SelectionItem) != null;

    // Reads a control back as text: the value of a value peer (a text box: through the UI Automation
    // client; a number box: its range value), "true" / "false" for a toggle or a
    // selection item, the name of the selected item of a selection container, the row texts of a
    // list with no selected item (a combo box with none is empty), the text of a TextBlock with no
    // accessible name, and otherwise the accessible name.
    internal static async Task<string> ReadAsync(FrameworkElement element)
    {
        if (element is InfoBar)
            return string.Join(" ", Texts(element)); // the Message (and Title) the bar shows
        if (element is TextBlock block && string.IsNullOrEmpty(AutomationProperties.GetName(block)))
            return StripGlyphs(block.Text);
        // The choice of a combo box whose items are drawn (a pictogram and a text) is read by the accessible name of the item,
        // the name `SelectByNameAsync` chooses it by: the value peer of such a box has no text to give.
        if (element is ComboBox { SelectedItem: ComboBoxItem chosen } &&
            AutomationProperties.GetName(chosen) is { Length: > 0 } chosenName)
            return chosenName;
        AutomationPeer peer = PeerOf(element);
        if (UsesUiaValue(element))
            return await UiaClient.ReadAsync(AutomationProperties.GetAutomationId(element));
        if (Pattern<IValueProvider>(peer, PatternInterface.Value) is { } value)
            return value.Value;
        if (Pattern<IRangeValueProvider>(peer, PatternInterface.RangeValue) is { } range)
            return range.Value.ToString("R", System.Globalization.CultureInfo.InvariantCulture);
        if (Pattern<IToggleProvider>(peer, PatternInterface.Toggle) is { } toggle)
            return Bool(toggle.ToggleState == ToggleState.On);
        if (Pattern<ISelectionItemProvider>(peer, PatternInterface.SelectionItem) is { } item)
            return Bool(item.IsSelected);
        if (Pattern<ISelectionProvider>(peer, PatternInterface.Selection) != null)
        {
            IList<AutomationPeer>? children = peer.GetChildren();
            if (children != null)
            {
                foreach (AutomationPeer child in children)
                {
                    if (Pattern<ISelectionItemProvider>(child, PatternInterface.SelectionItem) is { IsSelected: true })
                        return child.GetName();
                }
            }
            // A combo box with no selection is empty. A list with no selection falls through to its rows.
            if (element is ComboBox)
                return string.Empty;
        }
        // A list with no selected item (an ItemsControl, such as the lists of the report popup, or a ListView that the
        // page left without a selection) is read as the texts of its rows, one row per line (contracts/ui-test-mode.md:
        // `contains` on a list id).
        if (element is ItemsControl rowList && element is not ComboBox)
        {
            var rows = new List<string>();
            for (int i = 0; i < rowList.Items.Count; i++)
            {
                if (rowList.ContainerFromIndex(i) is DependencyObject container)
                    rows.Add(string.Join(" ", Texts(container)));
            }
            return string.Join("\n", rows);
        }
        // A group (a StackPanel with an automation id, such as the list of the dependents dialog) is read as the
        // texts of its children, one space between them; its accessible name is read when it shows no text.
        if (element is Panel)
        {
            List<string> texts = Texts(element);
            if (texts.Count != 0)
                return string.Join(" ", texts);
        }
        return peer.GetName();
    }

    // The text of every TextBlock shown under `root`, in tree order; collapsed subtrees and empty
    // texts are left out. The cells of a list row and the message of an InfoBar are read this way,
    // exactly as shown: leading and trailing spaces are kept (see StripGlyphs).
    internal static List<string> Texts(DependencyObject root)
    {
        var into = new List<string>();
        CollectTexts(root, into);
        return into;
    }

    private static void CollectTexts(DependencyObject node, List<string> into)
    {
        if (node is TextBlock block)
        {
            // Icon glyphs (private use area characters) are drawings, not text.
            string text = StripGlyphs(block.Text);
            if (text.Length != 0 && block.Visibility == Visibility.Visible)
                into.Add(text);
            return;
        }
        int count = VisualTreeHelper.GetChildrenCount(node);
        for (int i = 0; i < count; i++)
        {
            DependencyObject child = VisualTreeHelper.GetChild(node, i);
            if (child is UIElement { Visibility: Visibility.Collapsed })
                continue;
            CollectTexts(child, into);
        }
    }

    // Only the private use area characters are removed: the icon glyphs a control draws beside its
    // text (the severity icon of an InfoBar) are drawings, not text, and the control adds them itself.
    // Nothing else is removed, and in particular not the spaces around the text: the scenario text is
    // not trimmed, so a trim here would make a correct cell such as "  padded  " fail, and would hide
    // a control that drops its leading or trailing spaces.
    private static string StripGlyphs(string text)
    {
        var kept = new System.Text.StringBuilder(text.Length);
        foreach (char c in text)
            if (c < '' || c > '')
                kept.Append(c);
        return kept.ToString();
    }

    // Every Button under `root` (a dialog), in tree order, with the text it shows.
    internal static void CollectButtons(DependencyObject root, List<Button> into, ref bool isDialog)
    {
        if (root is ContentDialog)
            isDialog = true;
        if (root is Button button)
        {
            into.Add(button);
            if (button.Name is "PrimaryButton" or "SecondaryButton" or "CloseButton")
                isDialog = true;
        }
        int count = VisualTreeHelper.GetChildrenCount(root);
        for (int i = 0; i < count; i++)
            CollectButtons(VisualTreeHelper.GetChild(root, i), into, ref isDialog);
    }

    private static string Bool(bool on) => on ? "true" : "false";

    // The text form of a JSON scalar as a control reads back (booleans lower case, numbers as written).
    internal static string Text(JsonElement value)
    {
        switch (value.ValueKind)
        {
            case JsonValueKind.True:
                return "true";
            case JsonValueKind.False:
                return "false";
            case JsonValueKind.String:
                return value.GetString() ?? string.Empty;
            default:
                return value.GetRawText();
        }
    }
}
