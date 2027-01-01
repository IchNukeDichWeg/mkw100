using System.Linq;
using System.Windows.Controls;

namespace Mkw100.Window
{
    // All versions: what is installed, what can be added, and the way to a newer or the earlier one.
    sealed class VersionsPage : Page
    {
        readonly StackPanel news = new StackPanel(), installed = new StackPanel(), more = new StackPanel();
        readonly TextBlock moreTitle = Ui.Text("H2", "Add a version");
        string shown;

        public VersionsPage(Shell shell) : base(shell)
        {
            Body.Margin = new System.Windows.Thickness(30, 22, 30, 18);
            Body.Children.Add(Ui.Text("H1", "Versions"));
            news.Margin = new System.Windows.Thickness(0, 16, 0, 0);
            Body.Children.Add(news);
            Body.Children.Add(Ui.Text("H2", "On this PC"));
            Body.Children.Add(installed);
            Body.Children.Add(moreTitle);
            Body.Children.Add(more);
        }

        public override void Refresh()
        {
            string now = Json.Write(new object[] { Shell.News, Shell.IsBusy("news"), Shell.State.Previous, Shell.State.Editions });
            if (now == shown) return;
            shown = now;
            news.Children.Clear();
            installed.Children.Clear();
            more.Children.Clear();
            news.Children.Add(NewsRow());
            foreach (Edition edition in Shell.State.Editions)
            {
                Edition one = edition;
                if (one.Installed) installed.Children.Add(InstalledRow(one));
                else if (one.Id == "gecko") more.Children.Add(Ui.Row(Mark.None, one.Title, "The normal game with the codes you choose", Ui.Button("Button", "Choose codes", delegate { Shell.ShowPage("Gecko"); })));
                else more.Children.Add(Ui.Row(Mark.None, one.Title, one.About, Ui.Button("Button", "Install", delegate { Shell.Go("main", () => Shell.AddEdition(one.Id)); }, "Install " + one.Title)));
            }
            moreTitle.Visibility = more.Children.Count > 0 ? System.Windows.Visibility.Visible : System.Windows.Visibility.Collapsed;
        }

        Border NewsRow()
        {
            News known = Shell.News;
            bool looking = Shell.IsBusy("news");
            Button look = Ui.Button("Button", looking ? "Looking..." : "Look for a newer one", delegate { Shell.Go("news", () => Shell.LookForNews(true)); });
            look.IsEnabled = !looking;
            Main = look;
            string current = "MKW100 " + Texts.Version(Shell.State.Version);
            if (known == null) return Ui.Row(Mark.None, current, looking ? "Looking for a newer version" : "Not looked for a newer version yet", look);
            if (known.Problem != null) return Ui.Row(Mark.Todo, current, known.Problem, look);
            if (!known.Available) return Ui.Row(Mark.Ok, current, "You have the newest version", look);
            Main = Ui.Button("YellowButton", "Update", delegate { Shell.Go("main", () => Shell.Update(null)); }, "Update to MKW100 " + known.Newest);
            return Ui.Row(Mark.Todo, "MKW100 " + known.Newest + " is out", "You have " + Texts.Version(Shell.State.Version) + ". Settings and saves stay.",
                known.Notes.Count == 0 ? null : Ui.Button("LineButton", "What is new", delegate { Shell.Go("question", Shell.ShowNews); }), Main);
        }

        Border InstalledRow(Edition one)
        {
            string before;
            Shell.State.Previous.TryGetValue(one.Id, out before);
            return Ui.Row(Mark.None, one.Title, one.About, Ui.Tag(one.Current ? "up to date" : "older version", one.Current),
                before == null ? null : Ui.Button("LineButton", before.Length == 0 ? "Version before" : "Back to " + before, delegate { Shell.Go("main", () => Shell.GoBack(one.Id)); }, "Go back to the version of " + one.Title + " before this one"),
                one.Current ? Ui.Button("LineButton", "Repair", delegate { Shell.Go("main", () => Shell.Repair(one.Id)); }, "Repair " + one.Title)
                    : Ui.Button("LineButton", "Update", delegate { Shell.Go("main", () => Shell.Update(new[] { one.Id })); }, "Update " + one.Title),
                Ui.Button("Button", "Play", delegate { Shell.Go("play", () => Shell.Play(one, false)); }, "Play " + one.Title));
        }
    }
}
