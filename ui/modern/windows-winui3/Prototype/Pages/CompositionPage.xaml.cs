using Microsoft.UI.Xaml.Controls;

namespace Loomora.WinUI.Prototype.Pages;

// The Composition page (spec 007, T015): the skeleton of the tab, the rail of six numbered sections and the stage, as
// contracts/ui-composition.md lays them out. No data is read and no control reacts yet; the logic comes in later tasks.
public sealed partial class CompositionPage : Page
{
    public CompositionPage()
    {
        InitializeComponent();
    }
}
