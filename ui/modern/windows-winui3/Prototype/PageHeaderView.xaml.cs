// The header of the shell for one page: its title, then the sub-window the page shows. While a sub-window is shown, the title is
// greyed, returns to its colour under the pointer, shows the hand cursor, and a click on it returns the page to its main window.
// Thread: the UI thread.
using Microsoft.UI.Input;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Automation;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Input;

namespace Loomora.WinUI.Prototype;

// What the header shows for a page: its title, and the sub-window the page is in (null on its main window) with the page itself,
// which returns to the main window.
internal sealed record PageHeader(string Title, string? SubWindow, ISubWindowTab? Tab);

// The title button. Its cursor is protected, so only a class derived from Button can set it.
internal sealed class PageTitleButton : Button
{
    private static readonly InputSystemCursor HandCursor = InputSystemCursor.Create(InputSystemCursorShape.Hand);

    // Shows the hand cursor while a click on the button returns to the main window.
    public void SetHandCursor(bool on) => ProtectedCursor = on ? HandCursor : null;
}

internal sealed partial class PageHeaderView : UserControl
{
    // True while the header shows a sub-window: the title is then greyed, and a click on it returns to the main window.
    private bool _inSubWindow;

    public PageHeaderView()
    {
        InitializeComponent();
        DataContextChanged += (_, args) => Show(args.NewValue as PageHeader);
    }

    // Shows the header: the title, and the sub-window with its separator when there is one.
    private void Show(PageHeader? header)
    {
        TitleText.Text = header?.Title ?? string.Empty;
        _inSubWindow = header?.SubWindow != null;
        Separator.Visibility = _inSubWindow ? Visibility.Visible : Visibility.Collapsed;
        Subtitle.Visibility = Separator.Visibility;
        Subtitle.Text = header?.SubWindow ?? string.Empty;
        TitleButton.IsTabStop = _inSubWindow;
        TitleButton.SetHandCursor(_inSubWindow);
        AutomationProperties.SetHelpText(TitleButton, _inSubWindow ? "Returns to " + header!.Title : string.Empty);
        ShowTitleColour(dimmed: _inSubWindow);
    }

    // The title is greyed while a sub-window is shown, in the colour of the secondary text.
    private void ShowTitleColour(bool dimmed) =>
        TitleText.Style = (Style)Resources[dimmed ? "DimmedTitleStyle" : "TitleStyle"];

    private void TitleButton_PointerEntered(object sender, PointerRoutedEventArgs e) => ShowTitleColour(dimmed: false);

    private void TitleButton_PointerExited(object sender, PointerRoutedEventArgs e) => ShowTitleColour(dimmed: _inSubWindow);

    private async void TitleButton_Click(object sender, RoutedEventArgs e)
    {
        if (DataContext is PageHeader { SubWindow: not null, Tab: { } tab })
            await tab.ReturnToMainAsync();
    }
}
