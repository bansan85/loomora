// The Tips dialog: one tip at a time with a pictogram, its title and its text, a counter with dots, and the buttons
// Previous and Next (the arrow keys too). It opens on the tip after the last one shown, which Settings keeps (Session/Tips.cs).
// Escape and the cross close it. Opened by the Tips link of the Home page. The ids are those of tests/ui/automation-ids.md,
// "Tips dialog". Thread: the UI thread.
using System;
using System.Collections.Generic;
using System.Globalization;
using System.Threading.Tasks;
using Loomora.WinUI.Session;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Automation;
using Microsoft.UI.Xaml.Automation.Peers;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Input;
using Microsoft.UI.Xaml.Media;
using Microsoft.UI.Xaml.Shapes;
using Windows.System;

namespace Loomora.WinUI.Prototype;

internal static class TipsDialog
{
    // A ContentDialog cannot be shown twice at once.
    private static bool open;

    // Shows the dialog and returns when it is closed. The index of the last tip shown is kept in the settings.
    public static async Task ShowAsync(XamlRoot root)
    {
        if (open)
            return;
        IReadOnlyList<Tip> tips = Tips.All;
        int index = Tips.StartIndex(Settings.Current.LastTip, tips.Count);
        ContentDialog dialog = new ContentDialog { XamlRoot = root };
        dialog.Content = BuildContent(tips, () => index, value => index = value, dialog.Hide);
        open = true;
        try
        {
            await dialog.ShowAsync();
        }
        catch (InvalidOperationException)
        {
            return; // another dialog is open: nothing was shown, nothing is remembered
        }
        finally
        {
            open = false;
        }
        Settings.Current.SetLastTip(index);
        ShellWindow.SaveSettings();
    }

    private static FrameworkElement BuildContent(IReadOnlyList<Tip> tips, Func<int> getIndex, Action<int> setIndex, Action hide)
    {
        FontIcon glyph = new FontIcon { FontSize = 24, Foreground = ThemeBrush("TextOnAccentFillColorPrimaryBrush") };
        Border disc = new Border
        {
            Width = 56, Height = 56, CornerRadius = new CornerRadius(28), VerticalAlignment = VerticalAlignment.Top,
            Background = ThemeBrush("AccentFillColorDefaultBrush"), Child = glyph,
        };
        TextBlock title = new TextBlock { TextWrapping = TextWrapping.Wrap };
        title.Style = (Style)Application.Current.Resources["SubtitleTextBlockStyle"];
        AutomationProperties.SetAutomationId(title, "tips.title-text");
        AutomationProperties.SetHeadingLevel(title, AutomationHeadingLevel.Level2);
        TextBlock text = new TextBlock { TextWrapping = TextWrapping.Wrap, MinHeight = 66 };
        text.Style = (Style)Application.Current.Resources["BodyTextBlockStyle"];
        AutomationProperties.SetAutomationId(text, "tips.body-text");
        StackPanel words = new StackPanel { Spacing = 8, Children = { title, text } };
        Grid body = new Grid { ColumnSpacing = 20, MinHeight = 96 };
        body.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto });
        body.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(1, GridUnitType.Star) });
        body.Children.Add(disc);
        body.Children.Add(words);
        Grid.SetColumn(words, 1);

        Button close = IconButton("tips.close-button", "Close tips", "Close (Esc)", new SymbolIcon(Symbol.Cancel));
        TextBlock heading = new TextBlock { Text = "Did you know…?", VerticalAlignment = VerticalAlignment.Center };
        heading.Style = (Style)Application.Current.Resources["BodyStrongTextBlockStyle"];
        Grid header = new Grid();
        header.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(1, GridUnitType.Star) });
        header.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto });
        header.Children.Add(heading);
        header.Children.Add(close);
        Grid.SetColumn(close, 1);

        TextBlock counter = new TextBlock { VerticalAlignment = VerticalAlignment.Center };
        counter.Style = (Style)Application.Current.Resources["CaptionTextBlockStyle"];
        counter.Foreground = ThemeBrush("TextFillColorSecondaryBrush");
        AutomationProperties.SetAutomationId(counter, "tips.counter-text");
        StackPanel dots = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 6, VerticalAlignment = VerticalAlignment.Center };
        AutomationProperties.SetAccessibilityView(dots, AccessibilityView.Raw);
        for (int i = 0; i < tips.Count; i++)
            dots.Children.Add(new Ellipse { Width = 6, Height = 6 });
        Button previous = IconButton("tips.previous-button", "Previous tip", "Previous tip (Left arrow)", new SymbolIcon(Symbol.Back));
        Button next = new Button { Tag = "window" };
        next.Content = new StackPanel
        {
            Orientation = Orientation.Horizontal, Spacing = 8,
            Children = { new TextBlock { Text = "Next" }, new SymbolIcon(Symbol.Forward) },
        };
        next.Style = (Style)Application.Current.Resources["AccentButtonStyle"];
        AutomationProperties.SetAutomationId(next, "tips.next-button");
        AutomationProperties.SetName(next, "Next tip");
        ToolTipService.SetToolTip(next, "Next tip (Right arrow)");
        StackPanel progress = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 16, Children = { counter, dots } };
        StackPanel buttons = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 8, Children = { previous, next } };
        Grid footer = new Grid();
        footer.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(1, GridUnitType.Star) });
        footer.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto });
        footer.Children.Add(progress);
        footer.Children.Add(buttons);
        Grid.SetColumn(buttons, 1);

        Grid card = new Grid { Width = 480, RowSpacing = 20 };
        card.RowDefinitions.Add(new RowDefinition { Height = GridLength.Auto });
        card.RowDefinitions.Add(new RowDefinition { Height = GridLength.Auto });
        card.RowDefinitions.Add(new RowDefinition { Height = GridLength.Auto });
        card.Children.Add(header);
        card.Children.Add(body);
        card.Children.Add(footer);
        Grid.SetRow(body, 1);
        Grid.SetRow(footer, 2);
        AutomationProperties.SetAutomationId(card, "tips.card");
        AutomationProperties.SetName(card, "Tip");

        void Show()
        {
            Tip tip = tips[getIndex()];
            glyph.Glyph = tip.Glyph;
            title.Text = tip.Title;
            text.Text = tip.Text;
            counter.Text = "Tip " + (getIndex() + 1).ToString(CultureInfo.InvariantCulture) + " of " +
                           tips.Count.ToString(CultureInfo.InvariantCulture);
            for (int i = 0; i < dots.Children.Count; i++)
                ((Ellipse)dots.Children[i]).Fill = ThemeBrush(i == getIndex() ? "AccentFillColorDefaultBrush" : "ControlStrongFillColorDefaultBrush");
        }

        void Step(Func<int, int, int> move)
        {
            setIndex(move(getIndex(), tips.Count));
            Show();
        }

        next.Click += (sender, args) => Step(Tips.Next);
        previous.Click += (sender, args) => Step(Tips.Previous);
        close.Click += (sender, args) => hide();
        card.KeyDown += (sender, args) =>
        {
            if (args.Key == VirtualKey.Right)
                Step(Tips.Next);
            else if (args.Key == VirtualKey.Left)
                Step(Tips.Previous);
            else if (args.Key == VirtualKey.Escape)
                hide();
            else
                return;
            args.Handled = true;
        };
        Show();
        return card;
    }

    private static Button IconButton(string id, string name, string tooltip, IconElement icon)
    {
        Button button = new Button { Content = icon, Tag = "window" };
        AutomationProperties.SetAutomationId(button, id);
        AutomationProperties.SetName(button, name);
        ToolTipService.SetToolTip(button, tooltip);
        return button;
    }

    private static Brush ThemeBrush(string resource) => (Brush)Application.Current.Resources[resource];
}
