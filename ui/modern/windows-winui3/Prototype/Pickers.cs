// Selection helpers for the prototype pages: a picker keeps its current choice when the sample value is absent.
using Microsoft.UI.Xaml.Controls;

namespace Loomora.WinUI.Prototype;

internal static class Pickers
{
    // Selects the entry of the box whose text is the given one (plain strings or ComboBoxItem).
    public static void Select(ComboBox box, string text)
    {
        for (int i = 0; i < box.Items.Count; i++)
        {
            string? label = box.Items[i] is ComboBoxItem item ? item.Content as string : box.Items[i] as string;
            if (label == text)
            {
                box.SelectedIndex = i;
                return;
            }
        }
    }
}
