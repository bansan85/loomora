// The Source tab of the Nails page (spec 012, User Story 1, FR-003 to FR-006): the Support and Image dropdowns, each entry with its
// thumbnail and its accessible name. Choosing a support resets the zone to New zone. The Zone dropdown is shown on the Zone tab.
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
    // The Tag of the entries that are not a project item: New zone and No picture.
    internal const string NewZoneKey = "new";

    // The key of the separator of the Zone dropdown: a disabled item between the zones and the shapes, never chosen.
    internal const string SeparatorKey = "separator";
    private const string NoPictureKey = "none";
    private const string NoPictureName = "No picture";
    private const string NewZoneLabel = "New zone";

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

    // The Support dropdown: the 2D supports of the project, each with its name and the number of zones stored on it.
    private void ShowSupports()
    {
        Quietly(() =>
        {
            SupportBox.Items.Clear();
            foreach (FrameInfo support in _supports)
            {
                int zones = _zones.Count(zone => zone.FrameId == (int)support.Id);
                UIElement thumbnail = SupportThumbnail(support);
                SupportBox.Items.Add(EntryOf(support.Id, support.Name,
                    RowOf(thumbnail, support.Name, Plural(zones, "zone") + " stored")));
            }
            SelectEntry(SupportBox, _frameId);
            SupportBox.IsEnabled = _supports.Count > 0;
        });
        ShowZones();
    }

    private void SupportBox_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        if (!_loading && SupportBox.SelectedItem is ComboBoxItem { Tag: uint frameId })
            ChooseSupport(frameId);
    }

    // The support chosen: its zone is New zone, with the default sizes and an unused name.
    private void ChooseSupport(uint frameId)
    {
        _frameId = frameId;
        _zoneId = null;
        _zoneName = UniqueName(NewZoneName, _zones.Select(zone => zone.Name));
        ResetZoneDefaults();
        ShowZones();
        ShowZoneBoxes();
        Changed();
    }

    // The keys of the Zone dropdown in their order: New zone, the stored zones (their ids), the separator, then the shapes (their
    // tokens). No zone depends on the picture content, so every stored zone of the support is given.
    internal static IEnumerable<object> ZoneBoxKeys(IEnumerable<int> zoneIds)
    {
        yield return NewZoneKey;
        foreach (int zoneId in zoneIds)
            yield return zoneId;
        yield return SeparatorKey;
        foreach (var entry in ShapeEntries)
            yield return entry.Token;
    }

    // The Zone dropdown: New zone, the stored zones of the chosen support, a separator and the shapes (ZoneBoxKeys). The shapes are
    // rebuilt here, so that their thumbnails show the picture chosen in the Source step. The selection is the zone, or the shape of
    // a new zone.
    private void ShowZones()
    {
        bool supportChosen = ChosenFrame != null;
        List<ZoneSummary> zones = ZonesOfSupport(_frameId).ToList();
        Task<BitmapImage?>? picture = ChosenImage?.ThumbnailPng is byte[] png ? DecodeThumbnailAsync(png) : null;
        List<ComboBoxItem> entries = ZoneBoxKeys(zones.Select(zone => zone.Id)).Select(key => EntryFor(key, zones, supportChosen, picture))
            .ToList();
        Quietly(() =>
        {
            ZoneBox.Items.Clear();
            foreach (ComboBoxItem entry in entries)
                ZoneBox.Items.Add(entry);
            SelectEntry(ZoneBox, _zoneId is int zoneId ? (object)zoneId : _shape);
            ZoneBox.IsEnabled = supportChosen;
        });
    }

    // The entry of one key of the Zone dropdown (ZoneBoxKeys).
    private ComboBoxItem EntryFor(object key, List<ZoneSummary> zones, bool supportChosen, Task<BitmapImage?>? picture)
    {
        if (key is int zoneId)
        {
            ZoneSummary zone = zones.First(candidate => candidate.Id == zoneId);
            string name = $"{zone.Name}, used by {Plural(zone.UseCount, "composition")}";
            return EntryOf(zone.Id, name, RowOf(ZoneThumbnail(zone.Id), zone.Name, Plural(zone.UseCount, "composition")));
        }
        if (Equals(key, SeparatorKey))
            return SeparatorOf();
        if (Equals(key, NewZoneKey))
            return EntryOf(NewZoneKey, NewZoneLabel, RowOf(NewZoneThumbnail(), NewZoneLabel), null,
                supportChosen ? null : "Choose a support first.");
        return ShapeEntryOf((string)key, picture);
    }

    // The separator: a disabled item with a line of box-drawing characters (U+2500). Its key is not a zone or a shape, so no choice
    // of the dropdown picks it.
    private static ComboBoxItem SeparatorOf()
    {
        var item = new ComboBoxItem { Tag = SeparatorKey, Content = new string('\u2500', 24), IsEnabled = false };
        AutomationProperties.SetName(item, "Separator");
        return item;
    }

    // The zones of a support, in the order of the list.
    private IEnumerable<ZoneSummary> ZonesOfSupport(uint? frameId) => _zones.Where(zone => zone.FrameId == (int?)frameId);

    // A choice of the Zone dropdown: a stored zone, New zone (which leaves a stored zone), or a shape. A shape is a new zone of that
    // shape: it leaves a stored zone first. CSV coordinates and the separator are not shapes, so they change nothing.
    private void ZoneBox_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        if (_loading || ZoneBox.SelectedItem is not ComboBoxItem { Tag: var key })
            return;
        if (key is int zoneId)
            _zoneId = zoneId;
        else if (Equals(key, NewZoneKey) && _zoneId != null)
            StartNewZone();
        else if (key is string token && token != ShapeCsv && NailsSession.ShapeNameOf(token) != null)
        {
            if (_zoneId != null)
                StartNewZone();
            _shape = token;
        }
        else
            return;
        ShowZoneBoxes();
        Changed();
    }

    // A new zone: the stored zone is left, the name is free and the sizes are the defaults.
    private void StartNewZone()
    {
        _zoneId = null;
        _zoneName = UniqueName(NewZoneName, _zones.Select(zone => zone.Name));
        ResetZoneDefaults();
    }

    // The Image dropdown: No picture first, then each picture of the project with its thumbnail, its name and its type.
    private void ShowImages()
    {
        var entries = new List<ComboBoxItem>
        {
            EntryOf(NoPictureKey, NoPictureName, RowOf(PlaceholderThumbnail(), NoPictureName), "nails.image-none"),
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
            SelectEntry(ImageBox, _imageId is uint imageKey ? (object)imageKey : NoPictureKey);
        });
    }

    private void ImageBox_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        if (_loading || ImageBox.SelectedItem is not ComboBoxItem { Tag: var key })
            return;
        if (key is uint imageId)
            ChooseImage(imageId);
        else if (Equals(key, NoPictureKey))
            ChooseImage(null);
    }

    // The image chosen: its picture kind is the type it has on the Images page. A fill the kind does not allow goes back to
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
        ShowPicture();
        ShowZones();
        Changed();
        if (reason != null)
            ShowRefusal($"Fill set to Outline. {FillLabel(previous)} {NoticeReason()}.");
    }

    // The reason after the fill name in the notice. Without a picture the native reason reads "a fill needs a picture",
    // which is not a sentence after the name, so the notice states the need itself (FR-019).
    private string NoticeReason() => PictureKindNow == PictureKind.None ? "needs a picture" : "needs solid shapes";
}
