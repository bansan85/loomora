// The drawing of a spool (SpoolIcon.xaml): its string takes the colour of the spool, the rest follows the theme.
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Media;

namespace Loomora.WinUI.Prototype;

public sealed partial class SpoolIcon : UserControl
{
    public static readonly DependencyProperty WoundStringProperty =
        DependencyProperty.Register(nameof(WoundString), typeof(Brush), typeof(SpoolIcon), new PropertyMetadata(null));

    public SpoolIcon()
    {
        InitializeComponent();
    }

    // The colour of the string wound on the spool.
    public Brush? WoundString
    {
        get => (Brush?)GetValue(WoundStringProperty);
        set => SetValue(WoundStringProperty, value);
    }
}
