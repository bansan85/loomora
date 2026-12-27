// The Images page (spec 004, T060), bound to the session. Import takes a PNG, JPEG or WebP image (the picker
// answer, then Services/Images.cs decodes it) and adds the image with loomora_editor_add_image: the source
// bytes, the upright PNG as target and the PNG thumbnail (256 px at most, smaller when it would pass 64 KiB). It asks
// nothing: the type and the mode are the ones loomora_image_detect gives. A click on a row, or the Edit item of its "…" menu, opens the editor in the page
// (ImagesPage.Edit.cs), where the person changes the name, the type or the image. The type and the mode are stored
// in compute.json (ADR 0025, the images section); the mode is the detected one, the editor never changes it. The Remove
// item of the menu asks through the dependents dialog. Every change goes through
// ProjectSession.EditAsync or EditWithDependentsAsync. Import creates a project when none is open. With no project, the
// editing controls of an image are disabled with the reason as their help text. A light project disables Import as well.
using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Text;
using System.Text.Json;
using System.Text.Json.Nodes;
using System.Threading.Tasks;
using Loomora.WinUI.Services;
using Loomora.WinUI.Session;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Automation;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Controls.Primitives;
using Microsoft.UI.Xaml.Input;
using Microsoft.UI.Xaml.Navigation;

namespace Loomora.WinUI.Prototype.Pages;

// One image of the project as the list shows it. ToString is the name, which is what assistive technology reads
// for the row (a record would otherwise read "ImageItem { Id = 1, ... }").
// The thumbnail (PNG) and the state of the "…" button are not part of the identity of a row: two rows of the same
// image are equal. TypeName is the type alone ("Photograph"), as the image dropdown of a String shows it (FR-006).
internal sealed record ImageItem(uint Id, string Name, string Summary, byte[]? ThumbnailPng = null, string TypeName = "")
{
    private Microsoft.UI.Xaml.Media.ImageSource? _thumbnail;

    // Why the "…" button of the row is disabled (no project, light project, another operation); null when it is
    // enabled. Set by the page before the list is shown.
    public string? BlockedReason { get; set; }

    public bool CanEdit => BlockedReason == null;

    public string ActionsHelp => BlockedReason ?? "Edits, renames or removes this image.";

    public string ActionsName => "Edit or remove " + Name;

    // One id per row (tests/ui/automation-ids.md, Images): images.image<N>-actions-button.
    public string ActionsId => "images.image" + Id.ToString(CultureInfo.InvariantCulture) + "-actions-button";

    // The issues of the image, as the Images list warns about them (ImageSetRules.IssuesOf). Set by the page before the list is shown.
    public IReadOnlyList<string> Issues { get; set; } = Array.Empty<string>();

    // The warning button of the row is shown only while the image has an issue.
    public Visibility WarningVisibility => Issues.Count > 0 ? Visibility.Visible : Visibility.Collapsed;

    // The issues, one per line: the tooltip and the help text of the warning button.
    public string WarningText => string.Join("\n", Issues);

    public string WarningName => "Warning for " + Name;

    // One id per row (tests/ui/automation-ids.md, Images): images.image<N>-warning-button.
    public string WarningId => "images.image" + Id.ToString(CultureInfo.InvariantCulture) + "-warning-button";

    public override string ToString() => Name;

    // What the row shows beside the name; null (the placeholder icon stays) when the image has no thumbnail.
    public Microsoft.UI.Xaml.Media.ImageSource? Thumbnail => ThumbnailPng == null ? null : _thumbnail ??= PngSource.FromPng(ThumbnailPng);

    public bool Equals(ImageItem? other) =>
        other != null && Id == other.Id && Name == other.Name && Summary == other.Summary;

    public override int GetHashCode() => HashCode.Combine(Id, Name, Summary);
}

public sealed partial class ImagesPage : Page, IEditorTab, ISubWindowTab
{
    // The sub-window names of the page header: the editor of a new image is opened by Import image.
    private const string ImportLabel = "Import image";
    private const string EditLabel = "Edit";

    // The jobs entry of the project (ADR 0025): its images section keeps the type and the mode of each image.
    private const string ComputeEntry = "compute.json";

    // The detected type and mode (core/include/loomora_image.h, LOOMORA_IMAGE_TYPE_* and LOOMORA_IMAGE_MODE_*).
    private const int TypeSolidShapes = 1;
    private const int TypePhotograph = 2;
    private const int ModeGray = 1;
    private const int ModeColor = 2;

    private const string ImportHelp =
        "Chooses an image (PNG, JPEG or WebP). It joins the project with the type and the mode detected for it, and you click its row to change the type.";

    // The ids of the row menu, created in code (tests/ui/automation-ids.md, Images).
    private const string EditMenuId = "images.edit-menu-item";
    private const string RemoveMenuId = "images.remove-menu-item";
    private const string NoProjectReason = "There is no project. Create or open a project first.";
    private const string BusyReason = "Another operation is in progress.";
    private const string NothingImported = "Nothing was imported and the project is unchanged.";

    private static ProjectSession Session => ProjectState.Session;

    // True while an import or a removal runs: the controls are disabled, so that one of them runs at a time.
    private bool _working;

    // The project (ProjectKey) whose editor the list asked for: the list asks once per project (OpenSetsAsync).
    private string _setsAskedFor = string.Empty;

    public ImagesPage()
    {
        InitializeComponent();
        // The images of the introduction of the list (ExplodedView).
        ImagesIntroImage.Source = ExplodedView.Source(ExplodedView.ImageFile);
        ImagesIntroPlainImage.Source = ExplodedView.Source(ExplodedView.PlainFile);
        InitializeEditor();
        Notice.WireAll(this);
        // The page is cached by its frame: it listens to the project state only while it is shown.
        Loaded += (sender, e) =>
        {
            ProjectState.Changed -= ProjectState_Changed;
            ProjectState.Changed += ProjectState_Changed;
            Refresh(null);
            _ = OpenSetsAsync();
        };
        Unloaded += (sender, e) => ProjectState.Changed -= ProjectState_Changed;
        Refresh(null);
    }

    // Each time the tab is opened, the highlighted layer of the introduction image blinks.
    protected override void OnNavigatedTo(NavigationEventArgs e)
    {
        base.OnNavigatedTo(e);
        ExplodedView.Blink(ImagesIntroImage, ImagesIntroPlainImage);
    }

    private void ProjectState_Changed(object? sender, EventArgs e)
    {
        Refresh(null);
        _ = OpenSetsAsync();
    }

    // The issues of the list read the anchored sets from the project editor (JobsEntry.AnchoredSetsOf), which a project opened from its
    // file has not created yet (research D4). The list opens it once per project, while the page is shown. A light project has no editor,
    // and a busy session is asked again when its operation ends. A failure is shown once and not asked again, so it does not loop.
    private async Task OpenSetsAsync()
    {
        if (!Session.HasProject)
        {
            _setsAskedFor = string.Empty;
            return;
        }
        string key = ProjectKey();
        if (Session.HasEditor || Session.IsLight || Session.IsBusy || key == _setsAskedFor)
            return;
        _setsAskedFor = key;
        SessionResult ensured = await Session.EnsureEditorAsync();
        if (!ensured.Succeeded && !ensured.Cancelled)
            Notice.Error("Read of the anchored nail sets", ensured.Reason,
                "The list shows no warning about the anchored nail sets.", "Fix the project file, then show the Images tab again.");
    }

    // ---- the list ----

    // Rebuilds the list from the session, keeping the selected image (or selecting `select`).
    private void Refresh(uint? select)
    {
        uint? keep = select ?? (ImageList.SelectedItem as ImageItem)?.Id;
        ImageItem[] rows = Rows();
        string? blocked = Blocked();
        foreach (ImageItem row in rows)
            row.BlockedReason = blocked;
        ImageList.ItemsSource = rows;
        ImageList.SelectedItem = rows.FirstOrDefault(row => row.Id == keep);
        ApplyState();
        CloseEditorIfGone();
    }

    // The images of the project in the order of the session, each with the type saved for it and its issues.
    internal static ImageItem[] Rows()
    {
        if (!Session.HasProject)
            return Array.Empty<ImageItem>();
        JsonObject? jobs = JobsBase(out _);
        Dictionary<uint, ImageFacts> facts = ReadImageFacts();
        IReadOnlyList<AnchoredSet> sets = JobsEntry.AnchoredSetsOf(Session);
        return Session.Items(Native.KindImage).Select(id =>
        {
            ImageFacts known = facts.TryGetValue(id, out ImageFacts? found) ? found : new ImageFacts(id, "Image " + id, 0, 0);
            string? type = Token(jobs, id, "type");
            return new ImageItem(id, known.Name, Summary(jobs, known), Session.ImageThumbnail(id),
                                 type == null ? string.Empty : TypeText(type))
            {
                Issues = IssuesOfImage(type, sets, id),
            };
        }).ToArray();
    }

    // The issues of an image in the list (ImageSetRules.IssuesOf). None while the editor is closed: the sets are read from the editor, and
    // AnchoredSetsOf is empty then, so a set issue would be wrong. The list shows them once the editor is open (OpenSetsAsync).
    private static IReadOnlyList<string> IssuesOfImage(string? type, IReadOnlyList<AnchoredSet> sets, uint image)
    {
        if (!Session.HasEditor)
            return Array.Empty<string>();
        List<SetFill> fills = OwnSets(sets, image)
            .Select(set => new SetFill(set.Name, JobsEntry.AnchoredRulesOf(Session, set.Id)?.Fill.Placement))
            .ToList();
        return ImageSetRules.IssuesOf(type ?? string.Empty, fills);
    }

    // "Photograph, 2400 × 3000 px": the type saved for the image, then its size.
    private static string Summary(JsonObject? jobs, ImageFacts facts)
    {
        var parts = new List<string>();
        string? type = Token(jobs, facts.Id, "type");
        if (type != null)
            parts.Add(TypeText(type));
        if (facts.Width > 0 && facts.Height > 0)
            parts.Add(facts.Width.ToString(CultureInfo.InvariantCulture) + " × "
                      + facts.Height.ToString(CultureInfo.InvariantCulture) + " px");
        return string.Join(", ", parts);
    }

    // The Import button: disabled, with the reason as help text, while another operation runs or while the project is
    // light (read-only, ReadOnly.Reason). With no project it is enabled: the import creates one. The "…" button of each
    // row follows Blocked, which also needs a project (ImageItem.BlockedReason, set by Refresh).
    private void ApplyState()
    {
        string? reason = ImportBlocked();
        ImportImageButton.IsEnabled = reason == null;
        string importHelp = Images.WebpReason is string webp ? ImportHelp + " " + webp : ImportHelp;
        AutomationProperties.SetHelpText(ImportImageButton, reason ?? importHelp);
        if (_edited != null)
            ApplyEditorState();
    }

    // Why an import cannot run now, or null when it can.
    private string? ImportBlocked() => ImportBlockReason(ReadOnly.Reason(Session), _working || Session.IsBusy);

    // Why an edit of an image (its row menu, its editor or its removal) cannot run now, or null when it can. An edit needs
    // a project first.
    private string? Blocked() => !Session.HasProject ? NoProjectReason : ImportBlocked();

    // The rule of the Import button. The read-only reason comes before the busy one, so that a light project shows it while
    // another operation runs. Without a project the read-only reason is null, so the button is enabled.
    internal static string? ImportBlockReason(string? readOnlyReason, bool busy) =>
        readOnlyReason ?? (busy ? BusyReason : null);

    // ---- the row menu ----

    private void ImageActions_Click(object sender, RoutedEventArgs e)
    {
        if (sender is FrameworkElement { DataContext: ImageItem image } anchor)
            ShowMenu(anchor, image);
    }

    // Keeps a tap on a button of the row (the warning or the "…" button) from reaching the row (ItemClick), so that the button does
    // not open the editor.
    private void ImageActions_Tapped(object sender, TappedRoutedEventArgs e) => e.Handled = true;

    // The warning button of a row: its issues in full, in a flyout below the button. A click, Enter or Space opens it.
    private void ImageWarning_Click(object sender, RoutedEventArgs e)
    {
        if (sender is FrameworkElement { DataContext: ImageItem image } anchor)
            ShowWarning(anchor, image);
    }

    // One text block per issue, in a flyout that the warning button opens.
    private static void ShowWarning(FrameworkElement anchor, ImageItem image)
    {
        var issues = new StackPanel { Spacing = 8, MaxWidth = 320 };
        foreach (string issue in image.Issues)
            issues.Children.Add(new TextBlock { Text = issue, TextWrapping = TextWrapping.Wrap });
        var flyout = new Flyout { Content = issues };
        flyout.ShowAt(anchor);
    }

    // A click on a row opens its editor, as Edit… does (OpenEditor checks Blocked).
    private void ImageList_ItemClick(object sender, ItemClickEventArgs e)
    {
        if (e.ClickedItem is ImageItem image)
            OpenEditor(image);
    }

    // Opens the menu of a row: Edit… and Remove. Nothing is shown while the row's button is disabled.
    private void ShowMenu(FrameworkElement anchor, ImageItem image)
    {
        if (Blocked() != null)
            return;
        var edit = new MenuFlyoutItem { Text = "Edit…" };
        AutomationProperties.SetAutomationId(edit, EditMenuId);
        AutomationProperties.SetName(edit, "Edit");
        edit.Click += (sender, args) => OpenEditor(image);
        var remove = new MenuFlyoutItem { Text = "Remove" };
        AutomationProperties.SetAutomationId(remove, RemoveMenuId);
        AutomationProperties.SetName(remove, "Remove");
        remove.Click += async (sender, args) => await RemoveImageAsync(image.Id, image.Name);

        // Below the button, its right edge aligned with it: the default placement opens the menu above the button.
        var flyout = new MenuFlyout { Placement = FlyoutPlacementMode.BottomEdgeAlignedRight };
        flyout.Items.Add(edit);
        flyout.Items.Add(remove);
        flyout.ShowAt(anchor);
    }

    // ---- import ----

    private async void ImportImage_Click(object sender, RoutedEventArgs e) => await AddImageAsync();

    // The + button: picks an image and adds it. The editor of the new image opens on Source, with no fill chosen.
    private async Task AddImageAsync()
    {
        if (ImportBlocked() != null)
            return;
        _working = true;
        Refresh(null);
        uint? added = null;
        try
        {
            added = await ImportAsync();
        }
        finally
        {
            _working = false;
            Refresh(added);
        }
        if (added is not uint id)
            return;
        _resetNotice = null;
        ShowEditorOf(id, StartTab(), newImage: true);
    }

    // The handle of the shell window, which owns the file picker.
    private static nint WindowHandle() =>
        ShellWindow.Current is ShellWindow shell ? WinRT.Interop.WindowNative.GetWindowHandle(shell) : 0;

    // The image files the picker offers; WebP only when the system decodes it.
    private static string[] ImageExtensions() =>
        Images.WebpSupported ? new[] { ".png", ".jpg", ".jpeg", ".webp" } : new[] { ".png", ".jpg", ".jpeg" };

    // The import of one image; returns the identifier of the image added, or null when nothing was added.
    private async Task<uint?> ImportAsync()
    {
        string? path = await Pickers.PickOpenFileAsync(WindowHandle(), ImageExtensions());
        if (path == null)
            return null;

        string file = Path.GetFileName(path);
        string operation = "Import of \"" + file + "\"";
        DecodedImage image;
        try
        {
            image = await Images.DecodeFileAsync(path);
        }
        catch (ImageException ex)
        {
            Notice.Error(operation, ex.Message, NothingImported, Images.WebpSupported
                ? "Choose another image." : "Choose a PNG or JPEG image.");
            return null;
        }

        (int Type, int Mode) detected;
        try
        {
            detected = await Images.DetectAsync(image.Image);
        }
        catch (ImageException ex)
        {
            Notice.Error(operation, ex.Message, NothingImported, "Choose another image.");
            return null;
        }

        // The jobs entry is read before the image is added, so that an entry that cannot be read adds nothing.
        JsonObject? before = JobsBase(out string? problem);
        if (before == null)
        {
            Notice.Error(operation, problem ?? "The compute parameters cannot be read.", NothingImported,
                "Fix the project file, then import again.");
            return null;
        }

        byte[] target;
        byte[] thumbnail;
        try
        {
            target = await Images.EncodePngAsync(image.Image);
            thumbnail = await Images.MakeStoredThumbnailPngAsync(image.Image);
        }
        catch (ImageException ex)
        {
            Notice.Error(operation, ex.Message, NothingImported, "Choose another image.");
            return null;
        }

        string name = Path.GetFileNameWithoutExtension(path);
        if (name.Length == 0)
            name = "Image";
        string json = ImageJson(name, image, detected);
        // With no project open the import creates one, as a save does on the Supports tab. It is created once the image is
        // valid, so that a cancelled picker or a refused image leaves no empty project behind.
        if (!Session.HasProject)
        {
            SessionResult created = Session.New(ProjectCommands.NewProjectTitle);
            if (!created.Succeeded)
            {
                Notice.Error(operation, created.Reason, created.Unchanged, "Try again.");
                return null;
            }
        }
        uint id = 0;
        // The thumbnail is kept inside the edit: the session tells the pages as soon as the edit is done, and the list
        // they rebuild then already finds it.
        SessionResult added = await Session.EditAsync(editor =>
        {
            int code = AddImage(editor, json, image.Source, target, thumbnail, out id);
            if (code == 0)
            {
                Session.StageImageThumbnail(id, thumbnail);
                Session.StageImageSource(id, image.Source);
            }
            return code;
        });
        if (!added.Succeeded)
        {
            Notice.Error(operation, added.Reason, added.Unchanged, "Try again.");
            return null;
        }

        // The image has its identifier now: its type and mode go to compute.json with the images of the project.
        string type = TypeToken(detected.Type);
        string mode = ModeToken(detected.Mode);
        JsonObject next = Pruned(before, Session.Items(Native.KindImage));
        SetAdjustments(next, id, type, mode);
        SessionResult stored = await StoreJobsAsync(next);
        if (!stored.Succeeded)
        {
            // An import that cannot keep its type and mode adds nothing: the new image is taken out again.
            await Session.EditAsync(editor => Native.EditorRemoveItem(editor, Native.KindImage, id, 0));
            Notice.Error(operation, stored.Reason, NothingImported, "Try again, or check the project file.");
            return null;
        }
        return id;
    }

    // The item of loomora_editor_add_image (core/include/loomora_project.h): name, color mode, shape and dimensions.
    // The colour mode of the image follows the type and the mode (see ColorModeOf). The shape comes from the
    // dimensions. The width_cm member is written only when the image has a width: the core clears it otherwise.
    private static string ImageJson(string name, DecodedImage image, (int Type, int Mode) chosen) =>
        ImageJson(name, ColorModeOf(chosen), image.Image.Width, image.Image.Height, null);

    internal static string ImageJson(string name, string colorMode, int width, int height, double? widthCm)
    {
        string shape = width > height ? "landscape" : width < height ? "portrait" : "square";
        var item = new JsonObject
        {
            ["name"] = name,
            ["color_mode"] = colorMode,
            ["shape"] = shape,
            ["width_px"] = width,
            ["height_px"] = height,
        };
        if (widthCm is double cm)
            item["width_cm"] = cm;
        return item.ToJsonString();
    }

    // Black and white for solid shapes in gray, gray for a photograph in gray, color in colour.
    private static string ColorModeOf((int Type, int Mode) chosen) =>
        chosen.Mode == ModeColor ? "color" : chosen.Type == TypeSolidShapes ? "bw" : "gray";

    private static unsafe int AddImage(nint editor, string json, byte[] source, byte[] target, byte[] thumbnail,
                                       out uint id)
    {
        fixed (byte* sourcePointer = source)
        fixed (byte* targetPointer = target)
        fixed (byte* thumbnailPointer = thumbnail)
            return Native.EditorAddImage(editor, json, sourcePointer, (nuint)source.Length, targetPointer,
                                         (nuint)target.Length, thumbnailPointer, (nuint)thumbnail.Length, out id);
    }

    // ---- remove ----

    // Removes the image after the confirmation of the results that use it (the dependents dialog).
    private async Task RemoveImageAsync(uint id, string name)
    {
        if (Blocked() != null)
            return;
        _working = true;
        Refresh(null);
        try
        {
            await RemoveAsync(id, name);
        }
        finally
        {
            _working = false;
            Refresh(null);
        }
    }

    private async Task RemoveAsync(uint id, string name)
    {
        string operation = "Removal of \"" + name + "\"";
        SessionResult removed = await DependentsDialog.EditAsync(XamlRoot, Session,
            (editor, confirm) => Native.EditorRemoveItem(editor, Native.KindImage, id, confirm),
            Native.KindImage, id, DependentsChange.Remove, "Removing the image \"" + name + "\"");
        if (removed.Cancelled)
            return;
        if (!removed.Succeeded)
        {
            Notice.Error(operation, removed.Reason, removed.Unchanged, "Try again.");
            return;
        }

        // The entry of the removed image leaves compute.json as well, so that the file does not keep it.
        JsonObject? before = JobsBase(out string? problem);
        if (before == null)
        {
            Notice.Error(operation, problem ?? "The compute parameters cannot be read.",
                "The image is removed from the project.", "Saving the project prunes its entry.");
            return;
        }
        JsonObject next = Pruned(before, Session.Items(Native.KindImage));
        if (next.ToJsonString() == before.ToJsonString())
            return;
        SessionResult stored = await StoreJobsAsync(next);
        if (!stored.Succeeded)
            Notice.Error(operation, stored.Reason, "The image is removed from the project.",
                "Saving the project prunes its entry.");
    }

    // ---- compute.json (ADR 0025 and 0029) ----

    // The jobs entry this page writes from: the entry as the project holds it now (the one the session staged, else the
    // one of the file), shared with every page that writes it. An empty one when the project has none; null with a
    // problem when it cannot be read.
    private static JsonObject? JobsBase(out string? problem)
    {
        problem = null;
        byte[]? bytes = Session.ReadEntry(ComputeEntry);
        if (bytes == null)
            return NewJobs();
        try
        {
            if (JsonNode.Parse(Encoding.UTF8.GetString(bytes)) is JsonObject parsed)
                return parsed;
        }
        catch (JsonException)
        {
            // not JSON: the problem below
        }
        problem = "The compute parameters of the project file (" + ComputeEntry + ") cannot be read.";
        return null;
    }

    private static JsonObject NewJobs() => new JsonObject { ["version"] = 1 };

    // Stores a jobs entry through the session: loomora_jobs_validate checks it against the images of the editor and
    // normalises it, then loomora_editor_set_compute stores the normalised text (one edit: the session is Dirty only
    // when it works). Nothing is staged when the check refuses the entry; the reason names the field.
    private static async Task<SessionResult> StoreJobsAsync(JsonObject jobs)
    {
        JobsCheck check = await Session.CheckJobsAsync(jobs.ToJsonString());
        if (!check.Succeeded || check.Normalised == null)
            return SessionResult.Fail(Native.ErrInvalidItem, check.Message, NothingImported);
        return await Session.SetComputeAsync(check.Normalised);
    }

    // A copy of the jobs entry whose images are the images in `imageIds` only: the entry of a removed image
    // goes, as the save would prune it.
    private static JsonObject Pruned(JsonObject jobs, IEnumerable<uint> imageIds)
    {
        JsonObject next = (JsonObject)jobs.DeepClone();
        if (next["images"] is JsonObject images)
        {
            var keep = new HashSet<string>(imageIds.Select(ImageKey));
            foreach (string key in images.Select(pair => pair.Key).ToList())
                if (!keep.Contains(key))
                    images.Remove(key);
        }
        return next;
    }

    // Sets the type and the mode of an image in a copy of the jobs entry, each when it is given (the images section is
    // created when it does not exist yet). The other members of the image's entry, brightness or contrast for example,
    // are kept.
    private static void SetAdjustments(JsonObject jobs, uint image, string? type, string? mode)
    {
        JsonObject images = jobs["images"] as JsonObject ?? new JsonObject();
        jobs["images"] = images;
        JsonObject entry = images[ImageKey(image)] as JsonObject ?? new JsonObject();
        images[ImageKey(image)] = entry;
        JsonObject adjustments = entry["adjustments"] as JsonObject ?? new JsonObject();
        entry["adjustments"] = adjustments;
        if (type != null)
            adjustments["type"] = type;
        if (mode != null)
            adjustments["mode"] = mode;
    }

    // The value of one adjustment of an image in the jobs entry, or null when it is not saved.
    private static string? Token(JsonObject? jobs, uint image, string member)
    {
        if (jobs?["images"] is JsonObject images
            && images[ImageKey(image)] is JsonObject entry
            && entry["adjustments"] is JsonObject adjustments
            && adjustments[member] is JsonValue value
            && value.TryGetValue(out string? token))
            return token;
        return null;
    }

    private static string ImageKey(uint id) => id.ToString(CultureInfo.InvariantCulture);

    private static string TypeToken(int type) => type == TypeSolidShapes ? "solid_shapes" : "photograph";

    private static string ModeToken(int mode) => mode == ModeGray ? "gray" : "color";

    private static string TypeText(string token) => token == "solid_shapes" ? "Solid shapes" : "Photograph";

    // ---- reading the images ----

    private unsafe delegate long ReadFn(byte* buffer, nuint capacity);

    // The name and the size of each image: from the editor's items when the editor exists (it holds the staged
    // changes), else from the file.
    private static unsafe Dictionary<uint, ImageFacts> ReadImageFacts()
    {
        var facts = new Dictionary<uint, ImageFacts>();
        nint editor = Session.EditorHandle;
        nint reader = Session.ReaderHandle;
        if (editor != 0)
        {
            AddFacts(ReadBytes((buffer, capacity) => Native.EditorItemsJson(editor, Native.KindImage, buffer, capacity)),
                     facts);
        }
        else if (reader != 0)
        {
            foreach (uint id in Session.Items(Native.KindImage))
                AddFacts(ReadBytes((buffer, capacity) =>
                             Native.ProjectItemJson(reader, Native.KindImage, id, buffer, capacity)), facts);
        }
        return facts;
    }

    private static void AddFacts(byte[]? json, Dictionary<uint, ImageFacts> facts)
    {
        if (json == null)
            return;
        try
        {
            using JsonDocument document = JsonDocument.Parse(json);
            JsonElement root = document.RootElement;
            if (root.ValueKind == JsonValueKind.Array)
            {
                foreach (JsonElement item in root.EnumerateArray())
                    AddFact(item, facts);
            }
            else
            {
                AddFact(root, facts);
            }
        }
        catch (JsonException)
        {
            // An unreadable item gives no name and no size: the list then shows "Image <id>".
        }
    }

    private static void AddFact(JsonElement item, Dictionary<uint, ImageFacts> facts)
    {
        if (item.ValueKind != JsonValueKind.Object || !item.TryGetProperty("id", out JsonElement id)
            || !id.TryGetUInt32(out uint value))
            return;
        string name = item.TryGetProperty("name", out JsonElement nameElement)
                      && nameElement.ValueKind == JsonValueKind.String
            ? nameElement.GetString() ?? string.Empty
            : string.Empty;
        long width = item.TryGetProperty("width_px", out JsonElement widthElement)
                     && widthElement.TryGetInt64(out long wide) ? wide : 0;
        long height = item.TryGetProperty("height_px", out JsonElement heightElement)
                      && heightElement.TryGetInt64(out long high) ? high : 0;
        string colorMode = item.TryGetProperty("color_mode", out JsonElement modeElement)
                           && modeElement.ValueKind == JsonValueKind.String
            ? modeElement.GetString() ?? string.Empty
            : string.Empty;
        double? widthCm = item.TryGetProperty("width_cm", out JsonElement cmElement) && cmElement.TryGetDouble(out double cm)
            ? cm
            : (double?)null;
        facts[value] = new ImageFacts(value, name.Length > 0 ? name : "Image " + value, width, height, colorMode, widthCm);
    }

    // The two-call convention of the C API: the length needed, then the bytes. Null on an error.
    private static unsafe byte[]? ReadBytes(ReadFn read)
    {
        long needed = read(null, 0);
        if (needed < 0)
            return null;
        var bytes = new byte[needed];
        if (needed == 0)
            return bytes;
        fixed (byte* pointer = bytes)
        {
            long written = read(pointer, (nuint)bytes.Length);
            return written == needed ? bytes : null;
        }
    }

    // The size in pixels, the colour mode and the width in centimetres (null when the image holds none).
    private sealed record ImageFacts(uint Id, string Name, long Width, long Height, string ColorMode = "", double? WidthCm = null);
}
