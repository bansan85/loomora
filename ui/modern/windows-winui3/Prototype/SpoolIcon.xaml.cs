// The drawing of a spool (SpoolIcon.xaml): its thread takes the colour of the spool, the rest follows the theme.
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Media;

namespace Loomora.WinUI.Prototype;

public sealed partial class SpoolIcon : UserControl
{
    public static readonly DependencyProperty ThreadProperty =
        DependencyProperty.Register(nameof(Thread), typeof(Brush), typeof(SpoolIcon), new PropertyMetadata(null));

    public SpoolIcon()
    {
        InitializeComponent();
    }

    // The colour of the thread wound on the spool.
    public Brush? Thread
    {
        get => (Brush?)GetValue(ThreadProperty);
        set => SetValue(ThreadProperty, value);
    }
}
