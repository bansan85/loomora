// The editor of a picture of the Images page. The Edit item of the "…" menu of a row (a click on the row does nothing)
// replaces the list with the editor, in the page itself (as the Supports page does): the name, the picture, its type
// and its mode. The person renames the image, changes the type or the mode, or replaces the picture with another file
// (Replace image: the new picture is decoded and detected at once, and its detected type and mode fill the two fields,
// which can still be changed). Save stores what changed and goes back to the list: the replacement goes through
// loomora_editor_replace_image, a new name or colour mode through loomora_editor_replace_item, both through the
// dependents dialog (a new name never asks; results that use the picture are removed after the person confirms a new
// colour mode or picture); the type and the mode go to compute.json (ADR 0025). Back changes nothing.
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

    // What the person chose in the editor: the name (trimmed, never empty), the type and the mode, and the picture
    // that replaces the current one (null when the picture stays).
    private sealed record EditChoice(string Name, int Type, int Mode, DecodedPicture? Replacement, string? ReplacementFile);

    // The image the editor shows: what the project held for it when the editor was opened (the name and size, the type
    // and the mode), and the project it belongs to.
    private sealed record EditedImage(ImageFacts Facts, (int Type, int Mode) Current, string ProjectKey);

    // The image being edited; null while the list is shown.
    private EditedImage? _edited;

    // The replacement chosen with Replace image (null when the picture stays), the reason the last one was refused, and
    // whether the picker is open.
    private DecodedPicture? _replacement;
    private string? _replacementFile;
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
        EditTypeBox.Items.Add(new ComboBoxItem { Content = "Solid shapes", Tag = TypeSolidShapes });
        EditTypeBox.Items.Add(new ComboBoxItem { Content = "Photograph", Tag = TypePhotograph });
        EditModeBox.Items.Add(new ComboBoxItem { Content = "Gray levels", Tag = ModeGray });
        EditModeBox.Items.Add(new ComboBoxItem { Content = "Colour", Tag = ModeColor });
    }

    // ---- the two views ----

    // Opens the editor on a picture of the list. Nothing opens while editing is blocked, or when the picture or the
    // compute parameters of the project cannot be read (the reason is shown).
    private void OpenEditor(ImageItem image)
    {
        if (Blocked() != null)
            return;
        string operation = "Edit of \"" + image.Name + "\"";
        if (!ReadImageFacts().TryGetValue(image.Id, out ImageFacts? facts))
        {
            Notice.Error(operation, "This image is not in the project.", NothingChanged, "Select another image.");
            return;
        }
        JsonObject? jobs = JobsBase(out string? problem);
        if (jobs == null)
        {
            Notice.Error(operation, problem ?? "The compute parameters cannot be read.", NothingChanged,
                "Fix the project file, then edit again.");
            return;
        }

        (int Type, int Mode) current = CurrentChoice(jobs, facts);
        _edited = new EditedImage(facts, current, ProjectKey());
        _replacement = null;
        _replacementFile = null;
        _replaceProblem = null;
        _choosing = false;
        EditorTitle.Text = "Edit \"" + facts.Name + "\"";
        EditNameBox.Text = facts.Name;
        EditImageText.Text = facts.Name;
        EditTypeBox.SelectedIndex = current.Type == TypeSolidShapes ? 0 : 1;
        EditModeBox.SelectedIndex = current.Mode == ModeGray ? 0 : 1;
        ApplyEditorState();
        ListScroll.Visibility = Visibility.Collapsed;
        EditorScroll.Visibility = Visibility.Visible;
    }

    // The list is the first view; the editor replaces it.
    private void ShowList()
    {
        _edited = null;
        _replacement = null;
        _replacementFile = null;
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
    // reason editing is blocked (read-only project, another operation). Save stays disabled while the name is refused or
    // a picture is being chosen.
    private void ApplyEditorState()
    {
        string? reason = Blocked();
        string? nameProblem = NameProblem(EditNameBox.Text);
        EditProblemText.Text = nameProblem ?? _replaceProblem ?? string.Empty;
        EditNameBox.IsEnabled = reason == null;
        EditTypeBox.IsEnabled = reason == null;
        EditModeBox.IsEnabled = reason == null;
        EditReplaceButton.IsEnabled = reason == null && !_choosing;
        EditSaveButton.IsEnabled = reason == null && nameProblem == null && !_choosing;
        AutomationProperties.SetHelpText(EditSaveButton, reason ?? string.Empty);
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
                _replacement = picture;
                _replacementFile = file;
                EditImageText.Text = edited.Facts.Name + " (replaced by " + file + ")";
                EditTypeBox.SelectedIndex = detected.Type == TypeSolidShapes ? 0 : 1;
                EditModeBox.SelectedIndex = detected.Mode == ModeGray ? 0 : 1;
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
        EditedImage? edited = _edited;
        if (edited == null || _choosing || Blocked() != null)
            return;
        var choice = new EditChoice(EditNameBox.Text.Trim(), TagOf(EditTypeBox), TagOf(EditModeBox), _replacement,
                                    _replacementFile);
        _working = true;
        Refresh(null);
        bool leave = false;
        try
        {
            leave = await SaveEditAsync(edited, choice);
        }
        finally
        {
            _working = false;
            if (leave)
                ShowList();
            Refresh(edited.Facts.Id);
        }
    }

    private static int TagOf(ComboBox box) => (int)((ComboBoxItem)box.SelectedItem).Tag;

    // Stores what the person changed. True when the editor can close (done, nothing to change, or the picture is
    // changed and only its type and mode failed, which is reported); false when nothing was changed, so that the person
    // can correct the choice and save again.
    private async Task<bool> SaveEditAsync(EditedImage edited, EditChoice choice)
    {
        ImageFacts facts = edited.Facts;
        string operation = "Edit of \"" + facts.Name + "\"";
        bool renamed = choice.Name != facts.Name;
        if (choice.Replacement == null && (choice.Type, choice.Mode) == edited.Current && !renamed)
            return true;

        // From here on the image is known by its new name: the item the core stores carries it.
        ImageFacts target = facts with { Name = choice.Name };
        string colorMode = ColorModeOf((choice.Type, choice.Mode));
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
        DecodedPicture? picture = choice.Replacement;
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

    // Keeps the type and the mode in compute.json, read again now: the picture change above has pruned nothing, but
    // the entry is the one the project holds after it.
    private async Task StoreChoiceAsync(ImageFacts facts, EditChoice choice, string operation)
    {
        JsonObject? jobs = JobsBase(out string? problem);
        if (jobs == null)
        {
            Notice.Error(operation, problem ?? "The compute parameters cannot be read.",
                "The picture is changed; its type and mode are not.", "Fix the project file, then edit again.");
            return;
        }
        string type = TypeToken(choice.Type);
        string mode = ModeToken(choice.Mode);
        JsonObject next = Pruned(jobs, Session.Items(Native.KindImage));
        SetAdjustments(next, facts.Id, type, mode);
        if (next.ToJsonString() != jobs.ToJsonString())
        {
            SessionResult stored = await StoreJobsAsync(next);
            if (!stored.Succeeded)
            {
                Notice.Error(operation, stored.Reason, "The picture is changed; its type and mode are not.",
                    "Try again.");
                return;
            }
        }
        string what = choice.ReplacementFile == null ? "is" : "now uses \"" + choice.ReplacementFile + "\" and is";
        ShellWindow.Current?.Notify("\"" + facts.Name + "\" " + what + " " + TypeText(type) + ", " + ModeText(mode)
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
