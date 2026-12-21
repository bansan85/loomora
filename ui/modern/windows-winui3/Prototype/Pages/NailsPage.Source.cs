// The Source tab of the Nails page (spec 012, User Story 1, FR-003 to FR-006): the Support and Image dropdowns, each entry with its
// thumbnail and its accessible name, and the name of the composition. Choosing a support resets the nailing area to New nailing area. The Nailing area dropdown is shown on the Nailing area tab.
using System;
using System.Collections.Generic;
using System.Globalization;
using System.Linq;
using System.Threading.Tasks;
using Loomora.WinUI.Session;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Automation;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Media.Imaging;

namespace Loomora.WinUI.Prototype.Pages;

public sealed partial class NailsPage
{
    // The Tag of the entries that are not a project item: New nailing area and No image.
    internal const string NewNailingAreaKey = "new";

    // The key of the separator of the Nailing area dropdown: a disabled item between the nailing areas and the shapes, never chosen.
    internal const string SeparatorKey = "separator";
    private const string NoImageKey = "none";
    private const string NoImageName = "No image";
    private const string NewNailingAreaLabel = "New nailing area";

    // The dropdown entries of a box, with their thumbnail and their accessible name. A disabled entry gives its reason as help text.
    internal static ComboBoxItem EntryOf(object key, string name, UIElement content, string? automationId = null,
                                         string? disabledReason = null)
    {
        var item = new ComboBoxItem { Tag = key, Content = content, IsEnabled = disabledReason == null };
        AutomationProperties.SetName(item, name);
        AutomationProperties.SetHelpText(item, disabledReason ?? string.Empty);
        if (automationId != null)
            AutomationProperties.SetAutomationId(item, automationId);
        return item;
    }

    // Selects the entry of a box whose Tag is the key. Nothing is selected when no entry has it.
    private static void SelectEntry(ComboBox box, object? key) =>
        box.SelectedItem = box.Items.OfType<ComboBoxItem>().FirstOrDefault(item => Equals(item.Tag, key));

    // A thumbnail-and-text row of a dropdown. The thumbnail has a column of ThumbnailSize, so the text starts at the same x in every
    // entry, with or without a second line.
    private static Grid RowOf(UIElement thumbnail, string text, string? subline = null)
    {
        var labels = new StackPanel { Spacing = 0, VerticalAlignment = VerticalAlignment.Center };
        labels.Children.Add(new TextBlock { Text = text, TextTrimming = TextTrimming.CharacterEllipsis });
        if (!string.IsNullOrEmpty(subline))
            labels.Children.Add(new TextBlock { Text = subline, Opacity = 0.7 });
        var row = new Grid { ColumnSpacing = 12 };
        row.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(ThumbnailSize) });
        row.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(1, GridUnitType.Star) });
        row.Children.Add(thumbnail);
        Grid.SetColumn(labels, 1);
        row.Children.Add(labels);
        return row;
    }

    // The Support dropdown: the 2D supports of the project, each with its thumbnail and its name.
    private void ShowSupports()
    {
        Quietly(() =>
        {
            SupportBox.Items.Clear();
            foreach (FrameInfo support in _supports)
            {
                UIElement thumbnail = SupportThumbnail(support);
                SupportBox.Items.Add(EntryOf(support.Id, support.Name, RowOf(thumbnail, support.Name)));
            }
            SelectEntry(SupportBox, _frameId);
            SupportBox.IsEnabled = _supports.Count > 0;
        });
        ShowNailingAreas();
    }

    private void SupportBox_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        if (!_loading && SupportBox.SelectedItem is ComboBoxItem { Tag: uint frameId })
            ChooseSupport(frameId);
    }

    // The support chosen: its nailing area is New nailing area, with the default sizes and an unused name.
    private void ChooseSupport(uint frameId)
    {
        _frameId = frameId;
        _nailingAreaId = null;
        _nailingAreaName = UniqueName(NewNailingAreaName, _nailingAreas.Select(nailingArea => nailingArea.Name));
        ResetNailingAreaDefaults();
        ShowNailingAreas();
        ShowNailingAreaBoxes();
        Changed();
    }

    // The keys of the Nailing area dropdown in their order: New nailing area, the stored nailing areas (their ids), the separator, then the shapes (their
    // tokens). No nailing area depends on the image content, so every stored nailing area of the support is given.
    internal static IEnumerable<object> NailingAreaBoxKeys(IEnumerable<int> nailingAreaIds)
    {
        yield return NewNailingAreaKey;
        foreach (int nailingAreaId in nailingAreaIds)
            yield return nailingAreaId;
        yield return SeparatorKey;
        foreach (var entry in ShapeEntries)
            yield return entry.Token;
    }

    // The Nailing area dropdown: New nailing area, the stored nailing areas of the chosen support, a separator and the shapes (NailingAreaBoxKeys). The shapes are
    // rebuilt here, so that their thumbnails show the image chosen in the Source step. The selection is the nailing area, or the shape of
    // a new nailing area.
    private void ShowNailingAreas()
    {
        bool supportChosen = ChosenFrame != null;
        List<NailingAreaSummary> nailingAreas = NailingAreasOfSupport(_frameId).ToList();
        Task<BitmapImage?>? image = ChosenImage?.ThumbnailPng is byte[] png ? DecodeThumbnailAsync(png) : null;
        List<ComboBoxItem> entries = NailingAreaBoxKeys(nailingAreas.Select(nailingArea => nailingArea.Id)).Select(key => EntryFor(key, nailingAreas, supportChosen, image))
            .ToList();
        Quietly(() =>
        {
            NailingAreaBox.Items.Clear();
            foreach (ComboBoxItem entry in entries)
                NailingAreaBox.Items.Add(entry);
            SelectEntry(NailingAreaBox, _nailingAreaId is int nailingAreaId ? (object)nailingAreaId : _shape);
            NailingAreaBox.IsEnabled = supportChosen;
        });
    }

    // The entry of one key of the Nailing area dropdown (NailingAreaBoxKeys).
    private ComboBoxItem EntryFor(object key, List<NailingAreaSummary> nailingAreas, bool supportChosen, Task<BitmapImage?>? image)
    {
        if (key is int nailingAreaId)
        {
            NailingAreaSummary nailingArea = nailingAreas.First(candidate => candidate.Id == nailingAreaId);
            string name = $"{nailingArea.Name}, used by {Plural(nailingArea.UseCount, "composition")}";
            return EntryOf(nailingArea.Id, name, RowOf(NailingAreaThumbnail(nailingArea.Id), nailingArea.Name, Plural(nailingArea.UseCount, "composition")));
        }
        if (Equals(key, SeparatorKey))
            return SeparatorOf();
        if (Equals(key, NewNailingAreaKey))
            return EntryOf(NewNailingAreaKey, NewNailingAreaLabel, RowOf(NewNailingAreaThumbnail(), NewNailingAreaLabel), null,
                supportChosen ? null : "Choose a support first.");
        return ShapeEntryOf((string)key, image);
    }

    // The separator: a disabled item with a line of box-drawing characters (U+2500). Its key is not a nailing area or a shape, so no choice
    // of the dropdown picks it.
    private static ComboBoxItem SeparatorOf()
    {
        var item = new ComboBoxItem { Tag = SeparatorKey, Content = new string('\u2500', 24), IsEnabled = false };
        AutomationProperties.SetName(item, "Separator");
        return item;
    }

    // The nailing areas of a support, in the order of the list.
    private IEnumerable<NailingAreaSummary> NailingAreasOfSupport(uint? frameId) => _nailingAreas.Where(nailingArea => nailingArea.FrameId == (int?)frameId);

    // A choice of the Nailing area dropdown: a stored nailing area, New nailing area (which leaves a stored nailing area), or a shape. A shape is a new nailing area of that
    // shape: it leaves a stored nailing area first. CSV coordinates and the separator are not shapes, so they change nothing.
    private void NailingAreaBox_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        if (_loading || NailingAreaBox.SelectedItem is not ComboBoxItem { Tag: var key })
            return;
        if (key is int nailingAreaId)
            _nailingAreaId = nailingAreaId;
        else if (Equals(key, NewNailingAreaKey) && _nailingAreaId != null)
            StartNewNailingArea();
        else if (key is string token && token != ShapeCsv && NailsSession.ShapeNameOf(token) != null)
        {
            if (_nailingAreaId != null)
                StartNewNailingArea();
            _shape = token;
        }
        else
            return;
        ShowNailingAreaBoxes();
        Changed();
    }

    // A new nailing area: the stored nailing area is left, the name is free and the sizes are the defaults.
    private void StartNewNailingArea()
    {
        _nailingAreaId = null;
        _nailingAreaName = UniqueName(NewNailingAreaName, _nailingAreas.Select(nailingArea => nailingArea.Name));
        ResetNailingAreaDefaults();
    }

    // The image a new composition starts with: the only image of the project. None when the project has no image or several.
    internal static uint? SoleImageId(IReadOnlyCollection<ImageItem> images) => images.Count == 1 ? images.Single().Id : (uint?)null;

    // The Image dropdown: No image first, then each image of the project with its thumbnail, its name and its type.
    private void ShowImages()
    {
        var entries = new List<ComboBoxItem>
        {
            EntryOf(NoImageKey, NoImageName, RowOf(PlaceholderThumbnail(), NoImageName), "nails.image-none"),
        };
        foreach (ImageItem image in _images)
        {
            string type = TypeLabel(KindOf(image));
            string name = type.Length == 0 ? image.Name : $"{image.Name}, {type}";
            entries.Add(EntryOf(image.Id, name, RowOf(ImageThumbnail(image), image.Name),
                "nails.image-" + image.Id.ToString(CultureInfo.InvariantCulture)));
        }
        Quietly(() =>
        {
            ImageBox.Items.Clear();
            foreach (ComboBoxItem entry in entries)
                ImageBox.Items.Add(entry);
            SelectEntry(ImageBox, _imageId is uint imageKey ? (object)imageKey : NoImageKey);
        });
    }

    private void ImageBox_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        if (_loading || ImageBox.SelectedItem is not ComboBoxItem { Tag: var key })
            return;
        if (key is uint imageId)
            ChooseImage(imageId);
        else if (Equals(key, NoImageKey))
            ChooseImage(null);
    }

    // The image chosen: its image kind is the type it has on the Images page. A fill the kind does not allow goes back to
    // outline, and the page says so.
    private void ChooseImage(uint? imageId)
    {
        string previous = _fill;
        _imageId = imageId;
        string? reason = FillRefusal(_fill);
        if (reason != null)
            _fill = FillOutline;
        ShowFills();
        ShowParameters();
        ShowImage();
        ShowNailingAreas();
        Changed();
        if (reason != null)
            ShowRefusal($"Fill set to Outline. {FillLabel(previous)} {NoticeReason()}.");
    }

    // The reason after the fill name in the notice. Without an image the native reason reads "a fill needs an image",
    // which is not a sentence after the name, so the notice states the need itself (FR-019).
    private string NoticeReason() => ImageKindNow == ImageKind.None ? "needs an image" : "needs solid shapes";
}
