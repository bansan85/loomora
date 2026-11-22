using System.Threading.Tasks;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;

namespace Loomora.WinUI.Prototype.Pages;

public sealed partial class ImagesPage : Page
{
    public ImagesPage()
    {
        InitializeComponent();
        Notice.WireAll(this);
        ImageList.ItemsSource = SampleData.Images;
        ImageList.SelectionChanged += (sender, e) => RemoveImageButton.IsEnabled = ImageList.SelectedItem != null;
    }

    // Opens the editor before the import. Confirming adds the picture to the project for this session only.
    private void ImportImage_Click(object sender, RoutedEventArgs e)
    {
        string name = "Picture " + (SampleData.Images.Count + 1);
        ImageEditorWindow editor = new ImageEditorWindow(ImageEditorMode.Import, name, null, ImageEdit.None,
            edit => AddImage(name));
        editor.Activate();
    }

    // The sample keeps the detected type and size; no file is read in this prototype.
    private static void AddImage(string name)
    {
        SampleData.Images.Add(new ImageRow(name, "Photo with shades", "2400 × 3000 px"));
        ProjectState.MarkDirty();
        ShellWindow.Current?.Notify("\"" + name + "\" is in the project for this session. " + Notice.Disclaimer);
    }

    // Removes the selected image after the confirmation of the results that use it.
    private async void RemoveImage_Click(object sender, RoutedEventArgs e)
    {
        if (ImageList.SelectedItem is not ImageRow image)
            return;

        bool accepted = await ProjectState.ConfirmDependentResultsAsync(XamlRoot,
            "Remove \"" + image.Name + "\"", ResultsUsingImage(image));
        if (!accepted)
            return;

        SampleData.Images.Remove(image);
        ProjectState.MarkDirty();
    }

    // SampleData links no result to an image, so no computed result uses it yet.
    private static int ResultsUsingImage(ImageRow image) => 0;
}
