// Finds controls by AutomationProperties.AutomationId and acts on them, or reads them back,
// through their automation peers only (invoke, value, toggle, selection). The runner never sets
// a value any other way (contracts/ui-test-mode.md, Rules). Every member must run on the UI
// thread.
using System;
using System.Collections.Generic;
using System.Text.Json;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Automation;
using Microsoft.UI.Xaml.Automation.Peers;
using Microsoft.UI.Xaml.Automation.Provider;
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

    private static T? Pattern<T>(AutomationPeer peer, PatternInterface kind) where T : class =>
        peer.GetPattern(kind) as T;

    internal static bool IsEnabled(FrameworkElement element) => PeerOf(element).IsEnabled();

    // The accessible name a screen reader reads (FR-040: every working control has one).
    internal static string Name(FrameworkElement element) => PeerOf(element).GetName();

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
        IInvokeProvider provider = Pattern<IInvokeProvider>(EnabledPeer(element), PatternInterface.Invoke)
                                   ?? throw new PeerException("the control has no invoke peer");
        provider.Invoke();
    }

    // Type into a text box or set an editable value.
    internal static void SetValue(FrameworkElement element, string value)
    {
        IValueProvider provider = Pattern<IValueProvider>(EnabledPeer(element), PatternInterface.Value)
                                  ?? throw new PeerException("the control has no value peer");
        if (provider.IsReadOnly)
            throw new PeerException("the value is read-only");
        provider.SetValue(value);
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

    // Choose the item of a selection container (combo box, list) whose name is `itemName`.
    internal static void SelectByName(FrameworkElement container, string itemName)
    {
        AutomationPeer peer = EnabledPeer(container);
        IList<AutomationPeer>? children = peer.GetChildren();
        if (children != null)
        {
            foreach (AutomationPeer child in children)
            {
                if (child.GetName() == itemName &&
                    Pattern<ISelectionItemProvider>(child, PatternInterface.SelectionItem) is { } item)
                {
                    item.Select();
                    return;
                }
            }
        }
        throw new PeerException("no item named \"" + itemName + "\"");
    }

    internal static bool SupportsToggle(FrameworkElement element) =>
        Pattern<IToggleProvider>(PeerOf(element), PatternInterface.Toggle) != null;

    internal static bool SupportsValue(FrameworkElement element) =>
        Pattern<IValueProvider>(PeerOf(element), PatternInterface.Value) != null;

    // A value peer that accepts typing (a combo box that is not editable has one that does not).
    internal static bool CanSetValue(FrameworkElement element) =>
        Pattern<IValueProvider>(PeerOf(element), PatternInterface.Value) is { IsReadOnly: false };

    internal static bool SupportsSelectionItem(FrameworkElement element) =>
        Pattern<ISelectionItemProvider>(PeerOf(element), PatternInterface.SelectionItem) != null;

    // Reads a control back as text: the value of a value peer, "true" / "false" for a toggle or a
    // selection item, the name of the selected item of a selection container (empty if none),
    // and otherwise the accessible name.
    internal static string Read(FrameworkElement element)
    {
        AutomationPeer peer = PeerOf(element);
        if (Pattern<IValueProvider>(peer, PatternInterface.Value) is { } value)
            return value.Value;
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
            return string.Empty;
        }
        return peer.GetName();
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
