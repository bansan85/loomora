// The checks of the String stage that need its page: the Show nails and the Show image check boxes under the stage, and the anchored
// count text under them. Each box starts checked, is labelled and named as its name says, has its automation id, and sits under the
// stage. The count text sits under the stage too, not in the Run panel. Called by Settings.SelfTest. Each failing check is added to
// the list as a sentence.
using System.Collections.Generic;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Automation;
using Microsoft.UI.Xaml.Controls;

namespace Loomora.WinUI.Prototype.Pages;

internal static class StringStageSelfTest
{
    internal static void Run(List<string> failures)
    {
        var page = new StringPage();
        CheckViewBox(failures, page, "ShowNailsBox", "Show nails", "string.show-nails-check");
        CheckViewBox(failures, page, "ShowPictureBox", "Show image", "string.show-image-check");
        CheckCountUnderStage(failures, page);
    }

    // The anchored count sits under the stage, with the view boxes, and is not in the Run panel.
    private static void CheckCountUnderStage(List<string> failures, StringPage page)
    {
        if (page.FindName("AnchoredCountBox") is not FrameworkElement count)
        {
            failures.Add("string stage, the anchored count text must exist on the page");
            return;
        }
        Expect(failures, IsUnder(count, page.FindName("StageHost")), "the anchored count text must sit under the stage");
        Expect(failures, !IsUnder(count, page.FindName("RunPanel")), "the anchored count text must not sit in the Run panel");
        Expect(failures, AutomationProperties.GetAutomationId(count) == "string.anchored-count-text",
            "the anchored count text must keep the id string.anchored-count-text");
    }

    // A view box under the stage: checked when the page opens, labelled and named as its label says, with its automation id.
    private static void CheckViewBox(List<string> failures, StringPage page, string name, string label, string id)
    {
        if (page.FindName(name) is not CheckBox box)
        {
            failures.Add("string stage, the " + label + " check box must exist on the page");
            return;
        }
        Expect(failures, box.IsChecked == true, "the " + label + " check box must start checked");
        Expect(failures, (string?)box.Content == label && AutomationProperties.GetName(box) == label,
            "the " + label + " check box must be labelled and named " + label);
        Expect(failures, AutomationProperties.GetAutomationId(box) == id,
            "the " + label + " check box must have the id " + id);
        Expect(failures, IsUnder(box, page.FindName("StageHost")), "the " + label + " check box must sit under the stage");
    }

    // True when `element` is `ancestor` or lies inside it.
    private static bool IsUnder(DependencyObject element, object? ancestor)
    {
        for (DependencyObject? current = element; current != null; current = (current as FrameworkElement)?.Parent)
            if (ReferenceEquals(current, ancestor))
                return true;
        return false;
    }

    private static void Expect(List<string> failures, bool condition, string what)
    {
        if (!condition)
            failures.Add("string stage, " + what);
    }
}
