// The accessibility steps of the runner (contracts/ui-test-mode.md): `expect_named`, `expect_live`,
// `expect_announced` and `expect_tab_order`. They read the window through the same peers and the
// same UI Automation client as a screen reader, never through the session objects.
using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Text;
using System.Text.Json;
using System.Runtime.InteropServices;
using System.Text.RegularExpressions;
using System.Threading.Tasks;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Automation;
using Microsoft.UI.Xaml.Automation.Peers;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Controls.Primitives;
using Microsoft.UI.Xaml.Input;
using Microsoft.UI.Xaml.Media;
using Windows.Foundation;

namespace Loomora.WinUI.UiTest;

internal sealed partial class ScenarioRunner
{
    private const int MaxProblemLines = 25;
    private const int MaxTabStops = 200;
    private const int TabSettleMs = 1000;

    private string _liveError = string.Empty;

    // The Tab key, posted to the window of the XAML content as the keyboard does (the window need not be
    // in front: the system keyboard input is never used, so another application never receives it and
    // two test runs side by side do not fight for the front).
    [LibraryImport("user32.dll", EntryPoint = "PostMessageW")]
    [return: MarshalAs(UnmanagedType.Bool)]
    private static partial bool PostMessageTo(nint window, uint message, nuint wParam, nint lParam);

    [LibraryImport("user32.dll", EntryPoint = "FindWindowExW", StringMarshalling = StringMarshalling.Utf16)]
    private static partial nint FindWindowEx(nint parent, nint after, string? className, string? title);

    private const uint WmKeyDown = 0x0100;
    private const uint WmKeyUp = 0x0101;
    private const nuint VkTab = 0x09;
    private const nuint VkShift = 0x10;

    // The window that receives the keyboard of the XAML content: the content bridge, a child of the main window.
    private static nint ContentWindow(nint main)
    {
        nint child = FindWindowEx(main, 0, "Microsoft.UI.Content.DesktopChildSiteBridge", null);
        return child != 0 ? child : main;
    }

    private static bool PressTab(nint main, bool shift)
    {
        nint window = ContentWindow(main);
        if (shift && !PostMessageTo(window, WmKeyDown, VkShift, 0x002A0001))
            return false;
        bool ok = PostMessageTo(window, WmKeyDown, VkTab, 0x000F0001) && PostMessageTo(window, WmKeyUp, VkTab, unchecked((nint)0xC00F0001));
        if (shift)
            PostMessageTo(window, WmKeyUp, VkShift, unchecked((nint)0xC02A0001));
        return ok;
    }

    // Before the first step: starts the listening for live-region events when the scenario has an
    // `expect_announced` step (the events of an action are only seen when the listening was started
    // before it).
    private async Task StartLiveEventsIfNeededAsync()
    {
        foreach (JsonElement step in _document.RootElement.GetProperty("steps").EnumerateArray())
        {
            if (step.ValueKind != JsonValueKind.Object || !step.TryGetProperty("expect_announced", out _))
                continue;
            try
            {
                await UiaClient.StartLiveEventsAsync();
            }
            catch (PeerException e)
            {
                _liveError = e.Message;
            }
            return;
        }
    }

    // ---- expect_named ----

    // Every working control under the scope ("window" is the whole main window: the shell and the page
    // shown) has an automation id that tests/ui/automation-ids.md lists, and an accessible name.
    private async Task ExpectNamedAsync(JsonElement step, string label, int timeout)
    {
        string scopeId = step.GetProperty("expect_named").GetString()!;
        DependencyObject? scope = scopeId == "window" ? _window.Content : await FindAsync(scopeId, timeout);
        if (scope == null)
        {
            NotFound(label, scopeId, timeout);
            return;
        }
        List<Regex>? listed = LoadListedIds(label);
        if (listed == null)
            return;
        var controls = new List<FrameworkElement>();
        CollectWorking(scope, controls);
        var problems = new List<string>();
        foreach (FrameworkElement control in controls)
        {
            string id = AutomationProperties.GetAutomationId(control);
            string what = Describe(control);
            if (id.Length == 0)
            {
                problems.Add(what + ": expected an automation id, read none");
                continue;
            }
            if (!listed.Exists(pattern => pattern.IsMatch(id)))
                problems.Add(id + ": expected an id listed in tests/ui/automation-ids.md, read " + Quote(id) + " not listed");
            string name;
            try
            {
                name = Peers.Name(control).Trim();
            }
            catch (PeerException)
            {
                name = string.Empty;
            }
            if (name.Length == 0)
                problems.Add(id + ": expected an accessible name, read none");
            if (control is ListViewBase list)
                CheckRowNames(list, id, problems);
        }
        if (problems.Count == 0)
        {
            _lines.Pass(Name, label, controls.Count + " working controls under " + scopeId +
                                      " have a listed automation id and an accessible name");
            return;
        }
        for (int i = 0; i < problems.Count && i < MaxProblemLines; i++)
            _lines.Fail(Name, label, "a11y." + problems[i]);
        if (problems.Count > MaxProblemLines)
            _lines.Fail(Name, label, "a11y.more: expected no more problems, read " + (problems.Count - MaxProblemLines) +
                                       " more of " + controls.Count + " controls");
    }

    // The ids listed in tests/ui/automation-ids.md; null (and a FAIL line) when the file cannot be read.
    private List<Regex>? LoadListedIds(string label)
    {
        string listFile = Path.Combine(UiTestMode.RepositoryRoot(), "tests", "ui", "automation-ids.md");
        try
        {
            return ListedIds(File.ReadAllText(listFile, Encoding.UTF8));
        }
        catch (IOException e)
        {
            _lines.Fail(Name, label, "ids: expected " + listFile + " to be readable, read " + e.Message);
            return null;
        }
    }

    // The rows of a list are named for a screen reader: not empty, and not the name of the row's class, which is what
    // the peer of a row reads when the item has no ToString().
    private static void CheckRowNames(ListViewBase list, string id, List<string> problems)
    {
        for (int i = 0; i < list.Items.Count; i++)
        {
            if (list.ContainerFromIndex(i) is not FrameworkElement container ||
                container is ContentControl { Content: null }) // a row the list has not filled yet has nothing to name
                continue;
            string name;
            try
            {
                name = Peers.Name(container).Trim();
            }
            catch (PeerException)
            {
                name = string.Empty;
            }
            string type = list.Items[i]?.GetType().FullName ?? string.Empty;
            if (name.Length == 0 || name == type)
                problems.Add(id + " row " + (i + 1) + ": expected a row name, read " + (name.Length == 0 ? "none" : Quote(name)) +
                             " (item " + type + ")");
        }
    }

    // The ids of the tables of tests/ui/automation-ids.md as patterns: a `<N>` stands for digits. An id is dotted
    // (page.control), or hyphenated without a page prefix (nails-positioning-layout-combo, kept as it is).
    private static List<Regex> ListedIds(string markdown)
    {
        var patterns = new List<Regex>();
        var seen = new HashSet<string>();
        foreach (Match span in Regex.Matches(markdown, "`((?:[a-z0-9][a-z0-9-]*\\.[^` ]+)|(?:[a-z0-9]+(?:-[a-z0-9]+)+))`"))
        {
            string id = span.Groups[1].Value;
            if (!seen.Add(id))
                continue;
            string escaped = Regex.Escape(id).Replace("<N>", "\\d+", StringComparison.Ordinal);
            patterns.Add(new Regex("^" + escaped + "$", RegexOptions.CultureInvariant));
        }
        return patterns;
    }

    // The working controls shown under the node: what a person operates or reads as a control.
    // Parts of a control's own template and the rows of a list are not the
    // application's controls (automation-ids.md, "Not covered").
    private static void CollectWorking(DependencyObject node, List<FrameworkElement> into)
    {
        if (node is UIElement { Visibility: Visibility.Collapsed })
            return;
        if (node is FrameworkElement element)
        {
            if (IsWorking(element) && element.ActualWidth > 0 && IsDeclared(element))
                into.Add(element);
            if (element is ListViewItem or GridViewItem or ComboBoxItem)
                return;
        }
        int count = VisualTreeHelper.GetChildrenCount(node);
        for (int i = 0; i < count; i++)
            CollectWorking(VisualTreeHelper.GetChild(node, i), into);
    }

    // Declared by the application (in a page or in the window), not made by the template of a control:
    // the chain of logical parents of such an element ends at a page or at the root of the window, that
    // of a template part ends inside the template.
    private static bool IsDeclared(FrameworkElement element)
    {
        if (element.Name == "TogglePaneButton")
            return false; // the pane button of the navigation template: its logical parent is the NavigationView
        FrameworkElement top = element;
        for (DependencyObject? parent = element.Parent; parent != null; parent = (parent as FrameworkElement)?.Parent)
        {
            if (parent is FrameworkElement next)
                top = next;
        }
        return top is Page || top.Name == "RootGrid";
    }

    private static bool IsWorking(FrameworkElement e) =>
        e is ButtonBase or TextBox or PasswordBox or NumberBox or ComboBox or Slider or ToggleSwitch or
            RadioButtons or ItemsControl or Expander or ProgressBar or InfoBar or NavigationViewItem or NavigationView;

    private static string Describe(FrameworkElement e)
    {
        string text = e is ContentControl { Content: string content } ? " " + Quote(content) : string.Empty;
        string name = e.Name.Length != 0 ? " x:Name=" + e.Name : string.Empty;
        return e.GetType().Name + name + text;
    }

    // ---- expect_focus ----

    // `{"expect_focus": "<id>"}`: the control has the keyboard focus. With `"selected": "all"` it is a TextBox whose whole text
    // is selected. Read again until the timeout of the step ends, since a page takes the focus once it is shown.
    private async Task ExpectFocusAsync(JsonElement step, string label, int timeout)
    {
        string id = step.GetProperty("expect_focus").GetString()!;
        bool selectAll = false;
        if (step.TryGetProperty("selected", out JsonElement mode))
        {
            if (mode.ValueKind != JsonValueKind.String || mode.GetString() != "all")
            {
                _lines.FailExpected(Name, label, id, "\"selected\": \"all\", or no selected key", mode.GetRawText());
                return;
            }
            selectAll = true;
        }
        FrameworkElement? element = await FindAsync(id, timeout, shownOnly: true);
        if (element == null)
        {
            NotFound(label, id, timeout);
            return;
        }
        DateTime end = DateTime.UtcNow.AddMilliseconds(timeout);
        string? problem = FocusProblem(element, selectAll);
        while (problem != null && DateTime.UtcNow < end)
        {
            await Task.Delay(50);
            problem = FocusProblem(element, selectAll);
        }
        string wanted = selectAll ? "the focus, with the whole text selected" : "the focus";
        if (problem == null)
            _lines.Pass(Name, label, id + " has " + wanted);
        else
            _lines.FailExpected(Name, label, id, wanted, problem);
    }

    // What is wrong with the focus of the element (or with its selection), or null when the step is met.
    private static string? FocusProblem(FrameworkElement element, bool selectAll)
    {
        if (element.XamlRoot == null)
            return "not in a window";
        object? focused = FocusManager.GetFocusedElement(element.XamlRoot);
        if (!ReferenceEquals(focused, element))
            return "focus on " + DescribeFocus(focused);
        if (!selectAll)
            return null;
        if (element is not TextBox box)
            return "no TextBox (" + element.GetType().Name + ")";
        if (box.Text.Length == 0 || box.SelectionStart != 0 || box.SelectionLength != box.Text.Length)
            return "selection of " + box.SelectionLength.ToString(CultureInfo.InvariantCulture) + " of " +
                   box.Text.Length.ToString(CultureInfo.InvariantCulture) + " characters";
        return null;
    }

    // The automation id of the focused element, or its class name when it has none.
    private static string DescribeFocus(object? focused)
    {
        if (focused is null)
            return "no element";
        if (focused is FrameworkElement element && AutomationProperties.GetAutomationId(element).Length > 0)
            return AutomationProperties.GetAutomationId(element);
        return focused.GetType().Name;
    }

    // ---- expect_live and expect_announced ----

    // The setting is read again until the timeout of the step ends, since the setting of a region can change
    // in the background (the nail plan export of a scenario does).
    private async Task ExpectLiveAsync(JsonElement step, string label, int timeout)
    {
        string id = step.GetProperty("expect_live").GetString()!;
        string wanted = step.TryGetProperty("setting", out JsonElement setting) ? setting.GetString() ?? "any" : "any";
        FrameworkElement? element = await FindAsync(id, timeout);
        if (element == null)
        {
            NotFound(label, id, timeout);
            return;
        }
        DateTime end = DateTime.UtcNow.AddMilliseconds(timeout);
        AutomationLiveSetting property = AutomationProperties.GetLiveSetting(element);
        AutomationLiveSetting peer = PeerLiveSetting(element);
        while (!IsLive(property, peer, wanted) && DateTime.UtcNow < end)
        {
            await Task.Delay(50);
            property = AutomationProperties.GetLiveSetting(element);
            peer = PeerLiveSetting(element);
        }
        if (IsLive(property, peer, wanted))
            _lines.Pass(Name, label, id + " is a live region (" + property.ToString().ToLowerInvariant() + ")");
        else
            _lines.FailExpected(Name, label, id, "a live region (" + wanted + ")",
                                "property " + property + ", peer " + peer);
    }

    // The element is a live region: its LiveSetting is Polite or Assertive (or the one the step names),
    // as the property and as its peer report it.
    private static bool IsLive(AutomationLiveSetting property, AutomationLiveSetting peer, string wanted) =>
        property != AutomationLiveSetting.Off && peer != AutomationLiveSetting.Off &&
        (wanted == "any" || (wanted == "polite" && property == AutomationLiveSetting.Polite) ||
         (wanted == "assertive" && property == AutomationLiveSetting.Assertive));

    private static AutomationLiveSetting PeerLiveSetting(FrameworkElement element)
    {
        try
        {
            return Peers.PeerOf(element).GetLiveSetting();
        }
        catch (PeerException)
        {
            return AutomationLiveSetting.Off;
        }
    }

    // The element raised a LiveRegionChanged event, seen by the UI Automation client, since the last
    // action step.
    private async Task ExpectAnnouncedAsync(JsonElement step, string label, int timeout)
    {
        string id = step.GetProperty("expect_announced").GetString()!;
        if (!UiaClient.LiveEventsStarted)
        {
            _lines.FailExpected(Name, label, id, "the live-region listening started",
                                _liveError.Length != 0 ? _liveError : "not started");
            return;
        }
        DateTime end = DateTime.UtcNow.AddMilliseconds(timeout);
        while (UiaClient.LiveEventCount(id) == 0 && DateTime.UtcNow < end)
            await Task.Delay(50);
        int count = UiaClient.LiveEventCount(id);
        if (count > 0)
            _lines.Pass(Name, label, id + " raised " + count + " live-region event(s)");
        else
            _lines.FailExpected(Name, label, id, "a live-region event since the last action",
                                "events from " + UiaClient.LiveEventSummary());
    }

    // ---- expect_tab_order ----

    private sealed class TabStop
    {
        internal string Label = string.Empty;
        internal FrameworkElement Element = null!;
        internal Rect Box;
    }

    // Tab (the key is posted to the window) from the control `first`, through the
    // controls of the scope, until the focus leaves the scope or comes back to a control already
    // visited. The stops must follow the reading order (rows from the top, each row from the left),
    // each stop must have an automation id (itself or the control it belongs to), and every working
    // control of the scope that can take the focus must be one of them.
    private async Task ExpectTabOrderAsync(JsonElement step, string label, int timeout)
    {
        string scopeId = step.GetProperty("expect_tab_order").GetString()!;
        List<Regex>? listed = LoadListedIds(label);
        if (listed == null)
            return;
        string firstId = step.GetProperty("first").GetString()!;
        FrameworkElement? scope = await FindAsync(scopeId, timeout);
        if (scope == null)
        {
            NotFound(label, scopeId, timeout);
            return;
        }
        FrameworkElement? first = await FindAsync(firstId, timeout);
        if (first == null)
        {
            NotFound(label, firstId, timeout);
            return;
        }
        nint handle = WinRT.Interop.WindowNative.GetWindowHandle(_window);
        // A list takes the focus on a row, which exists once the page has filled it: looked at again for a while.
        DateTime until = DateTime.UtcNow.AddMilliseconds(timeout);
        bool taken = FocusFirst(first);
        while (!taken && DateTime.UtcNow < until)
        {
            await Task.Delay(100);
            taken = FocusFirst(first);
        }
        if (!taken)
        {
            _lines.FailExpected(Name, label, firstId, "a control that takes the focus", "it refused the focus");
            return;
        }
        await IdleAsync();

        var stops = new List<TabStop>();
        var seen = new HashSet<string>();
        string wrapped = string.Empty;
        for (int i = 0; i < MaxTabStops; i++)
        {
            object? before = FocusManager.GetFocusedElement(scope.XamlRoot);
            if (before is not FrameworkElement focused || !IsInside(focused, scope))
                break;
            string stopLabel = IdOf(focused, listed);
            if (stops.Count == 0 || stops[stops.Count - 1].Label != stopLabel)
            {
                if (!seen.Add(stopLabel))
                {
                    wrapped = stopLabel;
                    break;
                }
                stops.Add(new TabStop { Label = stopLabel, Element = focused, Box = ContentBox(focused, scope) });
            }
            if (!PressTab(handle, false))
            {
                _lines.FailExpected(Name, label, "Tab", "the key posted to the window", "PostMessage refused it");
                return;
            }
            // The focus moves when the window has handled the key: looked at again until it changed. A focus that
            // does not move is the end of the Tab cycle of the scope.
            DateTime moveEnd = DateTime.UtcNow.AddMilliseconds(TabSettleMs);
            while (ReferenceEquals(FocusManager.GetFocusedElement(scope.XamlRoot), before) && DateTime.UtcNow < moveEnd)
                await Task.Delay(20);
            await IdleAsync();
        }

        var problems = new List<string>();
        for (int i = 0; i < stops.Count; i++)
        {
            if (stops[i].Label.StartsWith("(", StringComparison.Ordinal))
                problems.Add("stop" + (i + 1) + ": expected a control with an automation id, read " + stops[i].Label);
            if (i > 0 && !Follows(stops[i - 1].Box, stops[i].Box))
                problems.Add(stops[i].Label + ": expected to follow " + stops[i - 1].Label + " in reading order, read " +
                             "a stop at y=" + Math.Round(stops[i].Box.Y + stops[i].Box.Height / 2) + " x=" +
                             Math.Round(stops[i].Box.X) + " after y=" +
                             Math.Round(stops[i - 1].Box.Y + stops[i - 1].Box.Height / 2) + " x=" +
                             Math.Round(stops[i - 1].Box.X));
        }
        var candidates = new List<FrameworkElement>();
        CollectWorking(scope, candidates);
        foreach (FrameworkElement candidate in candidates)
        {
            if (!TakesFocus(candidate))
                continue;
            if (!stops.Exists(stop => IsInside(stop.Element, candidate)))
                problems.Add(IdOf(candidate, listed) + ": expected to be reached by Tab, read not reached");
        }
        string order = string.Join(" > ", stops.ConvertAll(stop => stop.Label));
        if (problems.Count == 0)
        {
            _lines.Pass(Name, label, stops.Count + " tab stops in reading order, every working control reached: " + order);
            return;
        }
        for (int i = 0; i < problems.Count && i < MaxProblemLines; i++)
            _lines.Fail(Name, label, "tab." + problems[i]);
        _lines.Fail(Name, label, "tab.order: expected reading order, read " + order +
                                   (wrapped.Length != 0 ? " (then back to " + wrapped + ")" : string.Empty));
    }

    // Gives the focus to the control; a list takes it on its first row (the list itself is not a stop).
    private static bool FocusFirst(FrameworkElement element)
    {
        if (element is Control control && control.Focus(FocusState.Keyboard))
            return true;
        return element is ItemsControl { Items.Count: > 0 } list &&
               list.ContainerFromIndex(0) is Control row && row.Focus(FocusState.Keyboard);
    }

    // The listed automation id of the element, or of the nearest control above it that has one (the parts
    // of a control's template carry ids of the framework, such as ExpanderToggleButton, that are not ours).
    private static string IdOf(FrameworkElement element, List<Regex> listed)
    {
        for (DependencyObject? node = element; node != null; node = VisualTreeHelper.GetParent(node))
        {
            if (node is FrameworkElement e)
            {
                string id = AutomationProperties.GetAutomationId(e);
                if (id.Length != 0 && listed.Exists(pattern => pattern.IsMatch(id)))
                    return id;
            }
        }
        return "(no id: " + element.GetType().Name + (element.Name.Length != 0 ? " " + element.Name : "") + ")";
    }

    private static bool IsInside(DependencyObject node, DependencyObject scope)
    {
        for (DependencyObject? n = node; n != null; n = VisualTreeHelper.GetParent(n))
        {
            if (n == scope)
                return true;
        }
        return false;
    }

    // Controls Tab is expected to reach. A radio button of a group is reached through the group (one
    // stop for the group, the arrow keys do the rest); a disabled control is skipped by Tab.
    private static bool TakesFocus(FrameworkElement e)
    {
        if (e is ItemsControl { Items.Count: 0 }) // an empty list takes no focus
            return false;
        if (!e.IsHitTestVisible || e is Control { IsEnabled: false } || e is ProgressBar or InfoBar or NavigationView or NavigationViewItem)
            return false;
        if (e is RadioButton && FindAncestor<RadioButtons>(e) != null)
            return false;
        return true;
    }

    private static T? FindAncestor<T>(DependencyObject node) where T : class
    {
        for (DependencyObject? n = VisualTreeHelper.GetParent(node); n != null; n = VisualTreeHelper.GetParent(n))
        {
            if (n is T found)
                return found;
        }
        return null;
    }

    // The box of the element in the content of the scope: scrolling does not move it.
    private static Rect ContentBox(FrameworkElement element, FrameworkElement scope)
    {
        Rect box = element.TransformToVisual(scope).TransformBounds(new Rect(0, 0, element.ActualWidth, element.ActualHeight));
        for (DependencyObject? n = VisualTreeHelper.GetParent(element); n != null && n != scope; n = VisualTreeHelper.GetParent(n))
        {
            if (n is ScrollViewer viewer)
            {
                box.X += viewer.HorizontalOffset;
                box.Y += viewer.VerticalOffset;
            }
        }
        return box;
    }

    // `next` comes after `previous` when it is on a lower row, or on the same row (centres closer than
    // half the smaller height) and not to the left.
    private static bool Follows(Rect previous, Rect next)
    {
        double previousCentre = previous.Y + previous.Height / 2;
        double nextCentre = next.Y + next.Height / 2;
        double half = Math.Min(previous.Height, next.Height) / 2;
        if (Math.Abs(nextCentre - previousCentre) <= half)
            return next.X >= previous.X - 1;
        return nextCentre > previousCentre;
    }
}
