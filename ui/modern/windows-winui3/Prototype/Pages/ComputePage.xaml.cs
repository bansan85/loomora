using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;

namespace Loomora.WinUI.Prototype.Pages;

public sealed partial class ComputePage : Page
{
    // Width in epx from which the three panels sit side by side (FR-008).
    private const double WideThreshold = 900;

    // null until the first layout, then true (side by side) or false (tabs).
    private bool? _wide;

    public ComputePage()
    {
        InitializeComponent();
        Notice.WireAll(this);
        UpdateVectorPanel();
        SizeChanged += OnPageSizeChanged;
        NarrowPivot.PivotItemLoaded += OnPivotItemLoaded;
    }

    private void OnModeChanged(object sender, SelectionChangedEventArgs e)
    {
        UpdateVectorPanel();
    }

    // The fill pattern options only apply to the vector / solid mode.
    private void UpdateVectorPanel()
    {
        if (VectorPanel == null || ModeBox == null)
            return;
        VectorPanel.Visibility = ModeBox.SelectedIndex == 0 ? Visibility.Visible : Visibility.Collapsed;
    }

    private void OnPageSizeChanged(object sender, SizeChangedEventArgs e)
    {
        bool wide = e.NewSize.Width >= WideThreshold;
        if (_wide == wide)
            return;
        _wide = wide;
        if (wide)
            ShowSideBySide();
        else
            ShowAsTabs();
    }

    // Detaches the three panels from wherever they are, so that the same instances can be placed again.
    private void DetachPanels()
    {
        Panels.Children.Clear();
        SourceScroll.Content = null;
        PreviewScroll.Content = null;
        ParamsScroll.Content = null;
    }

    private void ShowSideBySide()
    {
        DetachPanels();
        NarrowPivot.Visibility = Visibility.Collapsed;
        WideScroll.Visibility = Visibility.Visible;

        Panels.ColumnDefinitions.Clear();
        Panels.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(1, GridUnitType.Star) });
        Panels.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(1.6, GridUnitType.Star) });
        Panels.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(1, GridUnitType.Star) });

        Grid.SetColumn(SourcePanel, 0);
        Grid.SetColumn(PreviewPanel, 1);
        Grid.SetColumn(ParamsPanel, 2);
        Panels.Children.Add(SourcePanel);
        Panels.Children.Add(PreviewPanel);
        Panels.Children.Add(ParamsPanel);
        Rewire();
    }

    private void ShowAsTabs()
    {
        DetachPanels();
        Panels.ColumnDefinitions.Clear();
        Grid.SetColumn(SourcePanel, 0);
        Grid.SetColumn(PreviewPanel, 0);
        Grid.SetColumn(ParamsPanel, 0);

        SourceScroll.Content = SourcePanel;
        PreviewScroll.Content = PreviewPanel;
        ParamsScroll.Content = ParamsPanel;
        WideScroll.Visibility = Visibility.Collapsed;
        NarrowPivot.Visibility = Visibility.Visible;
        Rewire();
    }

    // Controls moved to a new parent are new in the visual tree: wire their buttons again (idempotent).
    private void Rewire()
    {
        DispatcherQueue.TryEnqueue(() => Notice.Wire(this));
    }

    // A tab realises its content when it is first selected.
    private void OnPivotItemLoaded(Pivot sender, PivotItemEventArgs args)
    {
        Notice.Wire(args.Item);
    }
}
