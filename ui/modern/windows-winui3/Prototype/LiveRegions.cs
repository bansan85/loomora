// Announces the changes of the status texts to a screen reader (FR-035).
//
// AutomationProperties.LiveSetting marks a text or an info bar as a live region, but WinUI does not raise the
// LiveRegionChanged event when its text changes or when it opens (the a11y-names scenario of the UI tests listens as
// a UI Automation client and received none). This class raises it: it watches every element of a page, or of the
// window, whose LiveSetting is Polite or Assertive (the text of a TextBlock, the opening and the text of an
// InfoBar) and raises the event of its automation peer at each change, the way a screen reader is told to read it.
using System.Runtime.CompilerServices;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Automation;
using Microsoft.UI.Xaml.Automation.Peers;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Media;

namespace Loomora.WinUI.Prototype;

internal static class LiveRegions
{
    // The roots already watched (a page cached by the frame is watched once).
    private static readonly ConditionalWeakTable<DependencyObject, object> Watched = new();

    // Watches the live regions of a page once it is loaded (its whole tree exists then, the collapsed parts included).
    internal static void WatchWhenLoaded(object? page)
    {
        if (page is not FrameworkElement root || Watched.TryGetValue(root, out _))
            return;
        Watched.Add(root, root);
        if (root.IsLoaded)
            Watch(root);
        else
            root.Loaded += (sender, args) => Watch(root);
    }

    // Watches the live regions under the root (the root included).
    internal static void Watch(DependencyObject root)
    {
        if (root is FrameworkElement element && AutomationProperties.GetLiveSetting(element) != AutomationLiveSetting.Off)
        {
            if (element is TextBlock text)
                text.RegisterPropertyChangedCallback(TextBlock.TextProperty, (sender, property) => Raise(text));
            else if (element is InfoBar bar)
            {
                bar.RegisterPropertyChangedCallback(InfoBar.IsOpenProperty, (sender, property) => Raise(bar));
                bar.RegisterPropertyChangedCallback(InfoBar.MessageProperty, (sender, property) => Raise(bar));
                bar.RegisterPropertyChangedCallback(InfoBar.TitleProperty, (sender, property) => Raise(bar));
            }
        }
        int count = VisualTreeHelper.GetChildrenCount(root);
        for (int i = 0; i < count; i++)
            Watch(VisualTreeHelper.GetChild(root, i));
    }

    // Tells the screen reader that the text of a live region shown with its text already set (a popup built at once) is there to read.
    internal static void Announce(UIElement element) => Raise(element);

    // A text that is empty, or an info bar that is closed, has nothing to read.
    private static void Raise(UIElement element)
    {
        if (element is TextBlock { Text.Length: 0 } || element is InfoBar { IsOpen: false })
            return;
        if (!AutomationPeer.ListenerExists(AutomationEvents.LiveRegionChanged))
            return;
        FrameworkElementAutomationPeer.CreatePeerForElement(element)?.RaiseAutomationEvent(AutomationEvents.LiveRegionChanged);
    }
}
