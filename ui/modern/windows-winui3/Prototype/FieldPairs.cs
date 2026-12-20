// The label and field pairs of the support editor. A pair is a Grid of two rows and two columns with a label (its TextBlock) and
// its field. Side by side, the label is in column 0 and the field in column 1, both in row 0. Stacked, the label is in row 0 and
// the field in row 1, under it. The XAML lays the pairs out stacked.
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;

namespace Loomora.WinUI.Prototype;

internal static class FieldPairs
{
    // The gap between a label and its field when stacked (px): the RowSpacing of the pairs in the XAML.
    private const double StackedGap = 4;

    // Places the field of a pair beside its label, or under it. The field is every child of the pair that is not its TextBlock.
    internal static void Place(Grid pair, bool sideBySide)
    {
        foreach (UIElement child in pair.Children)
        {
            if (child is FrameworkElement field and not TextBlock)
            {
                Grid.SetRow(field, sideBySide ? 0 : 1);
                Grid.SetColumn(field, sideBySide ? 1 : 0);
            }
        }
        // Side by side, the second row is empty: the gap between the rows is removed.
        pair.RowSpacing = sideBySide ? 0 : StackedGap;
    }

    // The width of a number box of a pair of fields (px). Side by side, the box is narrower so that its label keeps room in
    // the half of the row. Stacked, it keeps the width of the XAML (160 px).
    internal static double PairBoxWidth(bool sideBySide) => sideBySide ? 120 : 160;
}
