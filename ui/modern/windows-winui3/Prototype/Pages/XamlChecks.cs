// The helpers of the self-test checks that read a page built without a window.
using System.Linq;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;

namespace Loomora.WinUI.Prototype.Pages;

internal static class XamlChecks
{
    // True when `element` is `root`, or stands under it through the children of panels and borders. A page that is not loaded
    // gives no FrameworkElement.Parent, so the tree is walked downwards.
    internal static bool Holds(UIElement root, object? element) =>
        root.Equals(element) || root switch
        {
            Panel panel => panel.Children.Any(child => Holds(child, element)),
            Border border => border.Child != null && Holds(border.Child, element),
            _ => false,
        };
}
