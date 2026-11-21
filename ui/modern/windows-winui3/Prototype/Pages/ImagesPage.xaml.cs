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
        ShellWindow.Current?.Notify("\"" + name + "\" is in the project for this session. " + Notice.Disclaimer);
    }
}
