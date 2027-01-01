using System;
using System.IO;
using System.Linq;
using System.Threading.Tasks;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Media;
using System.Windows.Media.Imaging;
using System.Windows.Shapes;

namespace Mkw100.Window
{
    // Every day: the big Play button, news above it, and the other versions below.
    sealed class ReadyPage : Page
    {
        readonly Grid note;
        readonly TextBlock noteText, title = Ui.Text("P", ""), under = Ui.Text("P", "Racers and everything else: F10 in the game");
        readonly StackPanel noteButtons, others = new StackPanel();
        readonly TextBlock othersTitle = Ui.Text("H2", "Your other versions");
        readonly Button play, saved;
        string shown;

        public ReadyPage(Shell shell) : base(shell)
        {
            Body.Margin = new Thickness(0, 0, 0, 2);
            var hero = (Grid)Ui.Load("Hero.xaml");
            note = (Grid)hero.FindName("Note");
            noteText = (TextBlock)hero.FindName("NoteText");
            noteButtons = (StackPanel)hero.FindName("NoteButtons");
            LoadPicture((Rectangle)hero.FindName("Picture"));
            Body.Children.Add(hero);

            play = Ui.Button("BigButton", "Play", delegate { Shell.Go("play", () => Shell.Play(Shell.State.Main, false)); });
            title.FontSize = 18;
            title.LineHeight = 24;
            var words = new StackPanel { Margin = new Thickness(20, 0, 0, 0), VerticalAlignment = VerticalAlignment.Center };
            words.Children.Add(title);
            words.Children.Add(under);
            var line = new DockPanel { Margin = new Thickness(30, -58, 30, 0) };
            line.Children.Add(play);
            line.Children.Add(words);
            Body.Children.Add(line);

            var lower = new StackPanel { Margin = new Thickness(30, 0, 30, 0) };
            lower.Children.Add(othersTitle);
            lower.Children.Add(others);
            Body.Children.Add(lower);

            saved = Ui.Button("LineButton", "Continue saved race", delegate { Shell.Go("play", () => Shell.Play(Shell.State.Main, true)); });
            SetFoot(saved,
                Ui.Button("LineButton", "Recordings", delegate { Shell.Go("open", () => Shell.Open("recordings")); }, "Open the folder with your recordings"),
                Ui.Button("LineButton", "Save folder", delegate { Shell.Go("open", () => Shell.Open("saves")); }, "Open the folder with your saves"));
            Main = play;
        }

        // Read on another thread; the page shows a plain background until then, and for good when there is no picture.
        async void LoadPicture(Rectangle place)
        {
            string repo = Shell.Repo;
            if (repo == null) return;
            BitmapSource picture = await Task.Run(delegate { return ReadPicture(System.IO.Path.Combine(repo, @"docs\mkw100\pictures\start-10240.jpg")); });
            if (picture == null) return;
            place.Fill = new ImageBrush(picture) { Stretch = Stretch.UniformToFill };
        }

        static BitmapSource ReadPicture(string file)
        {
            try
            {
                if (!File.Exists(file)) return null;
                var picture = new BitmapImage();
                using (var stream = new MemoryStream(File.ReadAllBytes(file)))
                {
                    picture.BeginInit();
                    picture.CacheOption = BitmapCacheOption.OnLoad;
                    picture.StreamSource = stream;
                    picture.EndInit();
                }
                picture.Freeze();
                return picture;
            }
            catch (Exception e)
            {
                if (Places.IsDiskTrouble(e) || e is FileFormatException || e is OutOfMemoryException || e is System.Runtime.InteropServices.COMException) return null;
                throw;
            }
        }

        public override void Refresh()
        {
            Edition main = Shell.State.Main;
            Ui.Write(title, "*" + main.Title + "*");
            play.Content = Shell.IsBusy("play") ? "Starting..." : "Play";
            play.IsEnabled = !Shell.IsBusy("play");
            Ui.Name(play, "Play " + main.Title);
            saved.Visibility = Shell.State.SavedRaces > 0 ? Visibility.Visible : Visibility.Collapsed;
            // Only built anew when something changed, so the keyboard keeps its place.
            string now = Json.Write(new object[] { Shell.Notice, Shell.State.Crash == null ? null : Shell.State.Crash.Id, Shell.News == null ? null : Shell.News.Newest, Shell.News != null && Shell.News.Available,
                Shell.State.Editions.Select(e => e.Id + e.Title + e.Version + e.Current + e.Installed + e.FirstStart).ToArray() });
            if (now == shown) return;
            shown = now;
            RefreshNote(main);
            RefreshOthers(main);
        }

        void RefreshNote(Edition main)
        {
            noteButtons.Children.Clear();
            note.Visibility = Visibility.Visible;
            if (Shell.Notice != null)
            {
                Ui.Write(noteText, Shell.Notice);
                AddToNote(Ui.Button("Button", "OK", Shell.CloseNotice, "Close this note"));
            }
            else if (Shell.State.Crash != null)
            {
                Crash crash = Shell.State.Crash;
                Ui.Write(noteText, crash.Note(Shell.State.Title(crash.Edition), DateTime.Now));
                if (crash.CanRepair) AddToNote(Ui.Button("YellowButton", "Repair", delegate { Shell.Go("main", () => Shell.Repair(crash.Edition)); }, "Repair " + Shell.State.Title(crash.Edition)));
                else AddToNote(Ui.Button("YellowButton", "Copy report", delegate { Shell.Go("report", Shell.ReportCrash); }));
                AddToNote(Ui.Button("Button", "OK", delegate { Shell.Go("crash", Shell.CloseCrash); }, "Close this note"));
            }
            else if (Shell.News != null && Shell.News.Available)
            {
                Ui.Write(noteText, "*MKW100 " + Shell.News.Newest + " is out.* Settings and saves stay.");
                if (Shell.News.Notes.Count > 0) AddToNote(Ui.Button("Button", "What is new", delegate { Shell.Go("question", Shell.ShowNews); }));
                AddToNote(Ui.Button("YellowButton", "Update", delegate { Shell.Go("main", () => Shell.Update(null)); }, "Update to MKW100 " + Shell.News.Newest));
            }
            else if (main.FirstStart) Ui.Write(noteText, Shell.FirstStartText);
            else note.Visibility = Visibility.Collapsed;
        }

        void AddToNote(Button button)
        {
            button.FontSize = 14;
            if (button.Style == Ui.Style("Button")) button.Background = new SolidColorBrush(Color.FromRgb(0x38, 0x4D, 0x75));     // to stand out on the blue
            button.Padding = new Thickness(14, 6, 14, 7);
            button.Margin = new Thickness(noteButtons.Children.Count == 0 ? 14 : 8, 0, 0, 0);
            noteButtons.Children.Add(button);
        }

        void RefreshOthers(Edition main)
        {
            others.Children.Clear();
            foreach (Edition edition in Shell.State.Editions.Where(e => e.Installed && e != main))
            {
                Edition one = edition;
                others.Children.Add(Ui.Row(Mark.None, one.Title, one.About, Ui.Tag(one.Current ? "up to date" : "older version", one.Current),
                    one.Current ? null : Ui.Button("LineButton", "Update", delegate { Shell.Go("main", () => Shell.Update(new[] { one.Id })); }, "Update " + one.Title),
                    Ui.Button("Button", "Play", delegate { Shell.Go("play", () => Shell.Play(one, false)); }, "Play " + one.Title)));
            }
            bool none = others.Children.Count == 0;
            Ui.Write(othersTitle, none ? "More to play" : "Your other versions");
            if (none) others.Children.Add(Ui.Row(Mark.None, "Retro Rewind, Item Fever and more", "MKW100 can build them too, each with its own Play button.",
                Ui.Button("Button", "Add a version", delegate { Shell.ShowPage("Versions"); })));
        }
    }
}
