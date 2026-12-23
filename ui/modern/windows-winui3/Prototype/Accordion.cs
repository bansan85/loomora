// Blocks that open one at a time: a group of expanders of which one at most is open. Opening a block closes the others, from the
// person or from the code. Thread affinity: the UI thread, as the expanders.
using System.Collections.Generic;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;

namespace Loomora.WinUI.Prototype;

internal sealed class Accordion
{
    private readonly IReadOnlyList<Expander> _blocks;

    // Watches the blocks, in their order on the page. Precondition: at least one block.
    internal Accordion(params Expander[] blocks)
    {
        System.Diagnostics.Debug.Assert(blocks.Length > 0, "An accordion needs at least one block.");
        _blocks = blocks;
        foreach (Expander block in blocks)
            block.RegisterPropertyChangedCallback(Expander.IsExpandedProperty, Block_IsExpandedChanged);
    }

    // Opens the first block, which closes the others.
    internal void OpenFirst()
    {
        if (_blocks[0].IsExpanded)
            CloseAllBut(_blocks[0]);
        else
            _blocks[0].IsExpanded = true;
    }

    private void Block_IsExpandedChanged(DependencyObject sender, DependencyProperty property)
    {
        if (sender is Expander { IsExpanded: true } opened)
            CloseAllBut(opened);
    }

    private void CloseAllBut(Expander opened)
    {
        foreach (Expander block in _blocks)
        {
            if (block != opened)
                block.IsExpanded = false;
        }
    }
}
