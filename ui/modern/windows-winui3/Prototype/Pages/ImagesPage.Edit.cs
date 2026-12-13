// The editor of a picture of the Images page. A click on a row, or the Edit item of its "…" menu, replaces the list with
// the editor, in the page itself (as the Supports page does): the name, the picture, its type. The person renames the
// image, changes the type, or replaces the picture with another file (Replace image: the new picture is decoded and
// detected at once; its detected type fills the type field, and its detected mode is stored with it). OK stores what
// changed and goes back to the list: the replacement goes through loomora_editor_replace_image, a new name or colour
// mode through loomora_editor_replace_item, both through the dependents dialog (a new name never asks; results that use
// the picture are removed after the person confirms a new colour mode or picture); the type goes to compute.json
// (ADR 0025), and the mode only with a replacement. Back changes nothing. Leaving the tab stores the same changes, and the
// editor then shows the picture again.
using System;
using System.Linq;
using System.Text;
using System.Text.Json.Nodes;
using System.Threading.Tasks;
using Loomora.WinUI.Services;
using Loomora.WinUI.Session;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Automation;
using Microsoft.UI.Xaml.Controls;

namespace Loomora.WinUI.Prototype.Pages;

public sealed partial class ImagesPage
{
    private const string NothingChanged = "Nothing was changed and the project is unchanged.";

    // The limit of the core for the name of an item (kMaxNameBytes, core/src/format/model/common.hpp), in UTF-8 bytes.
    private const int MaxNameBytes = 256;

    // The picture chosen with Replace image: the decoded picture, its file name, and the mode detected for it.
    private sealed record ChosenPicture(DecodedPicture Picture, string FileName, int Mode);

    // What the person chose in the editor: the name (trimmed, never empty), the type, and the picture that replaces
    // the current one (null when the picture stays).
    private sealed record EditChoice(string Name, int Type, ChosenPicture? Replacement);

    // The image the editor shows: what the project held for it when the editor was opened (the name and size, the type
    // and the mode), and the project it belongs to.
    private sealed record EditedImage(ImageFacts Facts, (int Type, int Mode) Current, string ProjectKey);

    // The image being edited; null while the list is shown.
    private EditedImage? _edited;

    // The picture chosen with Replace image (null when the picture stays), the reason the last one was refused, and
    // whether the picker is open.
    private ChosenPicture? _replacement;
    private string? _replaceProblem;
    private bool _choosing;

    // Why a name cannot be kept for an image; null when it can. The name is compared trimmed.
    private static string? NameProblem(string text)
    {
        string name = text.Trim();
        if (name.Length == 0)
            return "The name cannot be empty.";
        if (Encoding.UTF8.GetByteCount(name) > MaxNameBytes)
            return "The name is longer than " + MaxNameBytes + " bytes.";
        return null;
    }

    private static string ProjectKey() => Session.HasProject ? Session.Path + "|" + Session.ProjectId : string.Empty;

    private void InitializeEditor()
    {
        var solidShapesIcon = (DataTemplate)Resources["SolidShapesIconTemplate"];
        var photographIcon = (DataTemplate)Resources["PhotographIconTemplate"];
        EditTypeBox.Items.Add(TypeItem("Solid shapes", solidShapesIcon, TypeSolidShapes));
        EditTypeBox.Items.Add(TypeItem("Photograph", photographIcon, TypePhotograph));
    }

    // A picture type of the list: its icon before its text. The automation name is the text, so a test finds the
    // item by it; the tag is the type.
    private static ComboBoxItem TypeItem(string text, DataTemplate icon, int type)
    {
        var item = new ComboBoxItem
        {
            Tag = type,
            Content = new StackPanel
            {
                Orientation = Orientation.Horizontal,
                Spacing = 8,
                Children =
                {
                    (UIElement)icon.LoadContent(),
                    new TextBlock { Text = text },
                },
            },
        };
        AutomationProperties.SetName(item, text);
        return item;
    }

    // ---- the two views ----

    // Opens the editor on a picture of the list. Nothing opens while editing is blocked.
    private void OpenEditor(ImageItem image)
    {
        if (Blocked() != null)
            return;
        ShowEditorOf(image.Id, "Edit of \"" + image.Name + "\"");
    }

    // Fills the editor with the picture `id` as the project holds it now, and shows the editor. False, with the reason shown,
    // when the picture or the compute parameters of the project cannot be read: the editor is then unchanged.
    private bool ShowEditorOf(uint id, string operation)
    {
        if (!ReadImageFacts().TryGetValue(id, out ImageFacts? facts))
        {
            Notice.Error(operation, "This image is not in the project.", NothingChanged, "Select another image.");
            return false;
        }
        JsonObject? jobs = JobsBase(out string? problem);
        if (jobs == null)
        {
            Notice.Error(operation, problem ?? "The compute parameters cannot be read.", NothingChanged,
                "Fix the project file, then edit again.");
            return false;
        }

        (int Type, int Mode) current = CurrentChoice(jobs, facts);
        _edited = new EditedImage(facts, current, ProjectKey());
        _replacement = null;
        _replaceProblem = null;
        _choosing = false;
        EditNameBox.Text = facts.Name;
        EditTypeBox.SelectedIndex = current.Type == TypeSolidShapes ? 0 : 1;
        ApplyEditorState();
        ListScroll.Visibility = Visibility.Collapsed;
        EditorScroll.Visibility = Visibility.Visible;
        return true;
    }

    // The list is the first view; the editor replaces it.
    public void ShowList()
    {
        _edited = null;
        _replacement = null;
        _replaceProblem = null;
        EditorScroll.Visibility = Visibility.Collapsed;
        ListScroll.Visibility = Visibility.Visible;
    }

    // The editor closes when the project is another one, or when the image it shows is no longer in the project.
    private void CloseEditorIfGone()
    {
        if (_edited is { } edited && !_working
            && (ProjectKey() != edited.ProjectKey || !Session.Items(Native.KindImage).Contains(edited.Facts.Id)))
            ShowList();
    }

    private void Back_Click(object sender, RoutedEventArgs e)
    {
        if (!_working)
            ShowList();
    }

    // The problem shown (the name's first, then the replacement's), and the state of the controls: they follow the
    // reason editing is blocked (read-only project, another operation). OK stays disabled while the name is refused or
    // a picture is being chosen.
    private void ApplyEditorState()
    {
        string? reason = Blocked();
        string? nameProblem = NameProblem(EditNameBox.Text);
        SetTextOrCollapse(EditProblemText, nameProblem ?? _replaceProblem ?? string.Empty);
        SetTextOrCollapse(EditImageText, _replacement == null ? string.Empty : "New picture: " + _replacement.FileName);
        EditNameBox.IsEnabled = reason == null;
        EditTypeBox.IsEnabled = reason == null;
        EditReplaceButton.IsEnabled = reason == null && !_choosing;
        EditSaveButton.IsEnabled = reason == null && nameProblem == null && !_choosing;
        AutomationProperties.SetHelpText(EditSaveButton, reason ?? string.Empty);
    }

    // Shows the text, or collapses the block when the text is empty, so that an empty block takes no space.
    private static void SetTextOrCollapse(TextBlock block, string text)
    {
        block.Text = text;
        block.Visibility = text.Length == 0 ? Visibility.Collapsed : Visibility.Visible;
    }

    private void EditName_TextChanged(object sender, TextChangedEventArgs e)
    {
        if (_edited != null)
            ApplyEditorState();
    }

    // ---- replacing the picture ----

    private async void EditReplace_Click(object sender, RoutedEventArgs e)
    {
        EditedImage? edited = _edited;
        if (edited == null || _choosing)
            return;
        _choosing = true;
        ApplyEditorState();
        try
        {
            string? path = await Pickers.PickOpenFileAsync(WindowHandle(), PictureExtensions());
            if (path == null || !ReferenceEquals(_edited, edited))
                return;
            string file = System.IO.Path.GetFileName(path);
            try
            {
                DecodedPicture picture = await Pictures.DecodeFileAsync(path);
                (int Type, int Mode) detected = await Pictures.DetectAsync(picture.Image);
                if (!ReferenceEquals(_edited, edited))
                    return;
                _replacement = new ChosenPicture(picture, file, detected.Mode);
                EditTypeBox.SelectedIndex = detected.Type == TypeSolidShapes ? 0 : 1;
                _replaceProblem = null;
            }
            catch (PictureException ex)
            {
                if (ReferenceEquals(_edited, edited))
                    _replaceProblem = ex.Message + " The image keeps its current picture.";
            }
        }
        finally
        {
            _choosing = false;
            if (_edited != null)
                ApplyEditorState();
        }
    }

    // ---- saving ----

    private async void EditSave_Click(object sender, RoutedEventArgs e)
    {
        if (_edited is { } edited && !_choosing && Blocked() == null && await StoreEditorAsync(edited))
            ShowList();
    }

    // Stores what the person changed in the editor of `edited`, with the page busy. True when the editor can close.
    private async Task<bool> StoreEditorAsync(EditedImage edited)
    {
        _working = true;
        Refresh(null);
        try
        {
            return await SaveEditAsync(edited, CurrentEditChoice());
        }
        finally
        {
            _working = false;
            Refresh(edited.Facts.Id);
        }
    }

    private EditChoice CurrentEditChoice() => new EditChoice(EditNameBox.Text.Trim(), TagOf(EditTypeBox), _replacement);

    private static int TagOf(ComboBox box) => (int)((ComboBoxItem)box.SelectedItem).Tag;

    // True when the choice differs from what the project holds for the picture: its name, its type, or a replaced picture.
    private static bool HasChanges(EditedImage edited, EditChoice choice) =>
        choice.Replacement != null || choice.Type != edited.Current.Type || choice.Name != edited.Facts.Name;

    // Stores what the person changed. True when the editor can close (done, nothing to change, or the picture is
    // changed and only its compute.json entry failed, which is reported); false when nothing was changed, so that the
    // person can correct the choice and save again.
    private async Task<bool> SaveEditAsync(EditedImage edited, EditChoice choice)
    {
        ImageFacts facts = edited.Facts;
        string operation = "Edit of \"" + facts.Name + "\"";
        bool renamed = choice.Name != facts.Name;
        if (!HasChanges(edited, choice))
            return true;

        // From here on the image is known by its new name: the item the core stores carries it. The mode is the detected
        // one of a replacement, else the one the project holds.
        ImageFacts target = facts with { Name = choice.Name };
        int mode = choice.Replacement?.Mode ?? edited.Current.Mode;
        string colorMode = ColorModeOf((choice.Type, mode));
        if (choice.Replacement != null || colorMode != facts.ColorMode || renamed)
        {
            SessionResult changed;
            try
            {
                changed = await ChangePictureAsync(target, choice, colorMode, "Change \"" + facts.Name + "\"");
            }
            catch (PictureException ex)
            {
                Notice.Error(operation, ex.Message, NothingChanged, "Choose another picture.");
                return false;
            }
            if (changed.Cancelled)
                return false;
            if (!changed.Succeeded)
            {
                Notice.Error(operation, changed.Reason, changed.Unchanged, "Try again.");
                return false;
            }
        }
        await StoreChoiceAsync(target, choice, operation);
        return true;
    }

    // ---- the editor as a tab (IEditorTab, Navigation.cs) ----

    // The tab is left with the editor open: what was changed is stored first, and the editor then shows the picture as the
    // project holds it. True when the tab can be left: nothing to store, or stored. False keeps the editor and its input, and the
    // reason is shown. Import adds a picture without an editor, so this page has no element to add.
    public bool EditorOpen => _edited != null;

    public async Task<bool> TryLeaveEditorAsync()
    {
        EditedImage? edited = _edited;
        if (edited == null)
            return true;
        EditChoice choice = CurrentEditChoice();
        string? refusal = EditorLeave.RefusalOf(HasChanges(edited, choice), NameProblem(choice.Name),
                                                Blocked() ?? (_choosing ? BusyReason : null));
        if (refusal != null)
        {
            Notice.Error("Edit of \"" + edited.Facts.Name + "\"", refusal, NothingChanged,
                         "Correct the value, or wait for the operation to end, then select the tab again.");
            return false;
        }
        if (!await StoreEditorAsync(edited))
            return false;
        ReopenEditor(edited.Facts.Id);
        return true;
    }

    // Shows the editor of the picture `id` as the project holds it now: its name may have changed.
    private void ReopenEditor(uint id)
    {
        if (!ShowEditorOf(id, "Edit of the image"))
            ShowList();
    }

    // The type and the mode the project keeps for the picture. When compute.json has none (a project made elsewhere),
    // they come from the colour mode of the picture: black and white is a solid-shapes picture.
    private static (int Type, int Mode) CurrentChoice(JsonObject jobs, ImageFacts facts)
    {
        string? type = Token(jobs, facts.Id, "type");
        string? mode = Token(jobs, facts.Id, "mode");
        int typeValue = type == null ? (facts.ColorMode == "bw" ? TypeSolidShapes : TypePhotograph)
                                     : type == "solid_shapes" ? TypeSolidShapes : TypePhotograph;
        int modeValue = mode == null ? (facts.ColorMode == "color" ? ModeColor : ModeGray)
                                     : mode == "gray" ? ModeGray : ModeColor;
        return (typeValue, modeValue);
    }

    // Replaces the picture (the one chosen, else the current one with its new colour mode) through the dependents
    // dialog. Throws PictureException when the replacement cannot be encoded.
    private async Task<SessionResult> ChangePictureAsync(ImageFacts facts, EditChoice choice, string colorMode,
                                                         string description)
    {
        uint id = facts.Id;
        DecodedPicture? picture = choice.Replacement?.Picture;
        if (picture == null)
        {
            if (facts.Width <= 0 || facts.Height <= 0)
                return SessionResult.Fail(Native.ErrInvalidItem, "The size of this picture cannot be read.", NothingChanged);
            string itemJson = ImageJson(facts.Name, colorMode, (int)facts.Width, (int)facts.Height);
            return await DependentsDialog.EditAsync(XamlRoot, Session,
                (editor, confirm) => Native.EditorReplaceItem(editor, Native.KindImage, id, itemJson, confirm),
                Native.KindImage, id, DependentsChange.Change, description);
        }

        byte[] target = await Pictures.EncodePngAsync(picture.Image);
        byte[] thumbnail = await Pictures.MakeThumbnailPngAsync(picture.Image);
        string json = ImageJson(facts.Name, colorMode, picture.Image.Width, picture.Image.Height);
        // The thumbnail and the source are kept inside the edit, before the session tells the pages that it changed.
        return await DependentsDialog.EditAsync(XamlRoot, Session,
            (editor, confirm) =>
            {
                int code = ReplaceImage(editor, id, json, picture.Source, target, thumbnail, confirm);
                if (code == 0)
                {
                    Session.StageImageThumbnail(id, thumbnail);
                    Session.StageImageSource(id, picture.Source);
                }
                return code;
            },
            Native.KindImage, id, DependentsChange.Change, description);
    }

    // Keeps the type in compute.json, read again now: the picture change above has pruned nothing, but the entry is the
    // one the project holds after it. The mode is written only for a replaced picture (its detected mode); otherwise the
    // mode the project holds stays as it is.
    private async Task StoreChoiceAsync(ImageFacts facts, EditChoice choice, string operation)
    {
        JsonObject? jobs = JobsBase(out string? problem);
        if (jobs == null)
        {
            Notice.Error(operation, problem ?? "The compute parameters cannot be read.",
                "The picture is changed, but its compute parameters are not.", "Fix the project file, then edit again.");
            return;
        }
        string type = TypeToken(choice.Type);
        string? mode = choice.Replacement == null ? null : ModeToken(choice.Replacement.Mode);
        JsonObject next = Pruned(jobs, Session.Items(Native.KindImage));
        SetAdjustments(next, facts.Id, type, mode);
        if (next.ToJsonString() != jobs.ToJsonString())
        {
            SessionResult stored = await StoreJobsAsync(next);
            if (!stored.Succeeded)
            {
                Notice.Error(operation, stored.Reason, "The picture is changed, but its compute parameters are not.",
                    "Try again.");
                return;
            }
        }
        string what = choice.Replacement == null ? "is" : "now uses \"" + choice.Replacement.FileName + "\" and is";
        ShellWindow.Current?.Notify("\"" + facts.Name + "\" " + what + " " + TypeText(type)
                                    + ". Save the project to keep it.");
    }

    private static unsafe int ReplaceImage(nint editor, uint id, string json, byte[] source, byte[] target,
                                           byte[] thumbnail, int confirm)
    {
        fixed (byte* sourcePointer = source)
        fixed (byte* targetPointer = target)
        fixed (byte* thumbnailPointer = thumbnail)
            return Native.EditorReplaceImage(editor, id, json, sourcePointer, (nuint)source.Length, targetPointer,
                                             (nuint)target.Length, thumbnailPointer, (nuint)thumbnail.Length, confirm);
    }
}
