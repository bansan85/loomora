using Microsoft.UI.Xaml.Controls;

namespace Loomora.WinUI.Prototype.Pages;

public sealed partial class ProjectPage : Page
{
    public ProjectPage()
    {
        InitializeComponent();
        RecentList.ItemsSource = SampleData.RecentProjects;
        Notice.WireAll(this);
    }
}
