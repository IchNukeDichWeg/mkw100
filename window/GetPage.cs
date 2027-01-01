using System.Linq;
using System.Windows;
using System.Windows.Controls;

namespace Mkw100.Window
{
    // The program alone, without an MKW100 folder: where should it go?
    sealed class GetPage : Page
    {
        readonly StackPanel where = new StackPanel(), needs = new StackPanel();
        readonly TextBlock beside = Ui.Text("FootText", "");
        readonly TextBlock hint = Ui.Text("P", "Do you have an MKW100 folder already? Then choose that one.");
        readonly Button get, back;

        public GetPage(Shell shell) : base(shell)
        {
            Body.Children.Add(Ui.Text("H1", "Set up MKW100"));
            Body.Children.Add(Ui.Text("H2", "Where should MKW100 go?"));
            Body.Children.Add(where);
            hint.FontSize = 14;
            Body.Children.Add(hint);
            Body.Children.Add(Ui.Text("H2", "What your PC needs"));
            Body.Children.Add(needs);
            get = Ui.Button("BigButton", "Get MKW100", delegate { Shell.Go("main", Shell.GetMkw100); });
            back = Ui.Button("LineButton", "Back", Shell.LeaveTrouble);
            back.Margin = new Thickness(0, 10, 0, 0);
            back.HorizontalAlignment = HorizontalAlignment.Left;
            SetFoot(get, beside);
            Main = get;
        }

        public override void Refresh()
        {
            Target target = Shell.Target;
            where.Children.Clear();
            string about = target.Problem ?? (target.Existing ? "MKW100 is there already. Your settings and saves stay."
                : target.FreeGb.HasValue ? Texts.Gigabytes(target.FreeGb.Value) + " free on this drive" : "");
            where.Children.Add(Ui.Row(target.Problem == null && target.Warnings.Count == 0 ? Mark.Ok : Mark.Todo, target.Folder, about,
                target.Suggestion == null ? null : Ui.Button("Button", "Make a folder in it", delegate { Shell.Go("main", () => Shell.UseTarget(target.Suggestion)); }, "Use " + target.Suggestion),
                Ui.Button(target.Suggestion == null ? "Button" : "LineButton", "Change folder", delegate { Shell.Go("main", Shell.ChooseTarget); })));
            foreach (string warning in target.Warnings) where.Children.Add(Ui.Row(Mark.Todo, warning, ""));
            needs.Children.Clear();
            needs.Children.Add(Shell.GitFound ? Ui.Row(Mark.Ok, "Git", "It is there") : Ui.Row(Mark.Todo, "Git", "A free program that downloads MKW100. It is missing on this PC.",
                Ui.Button("Button", "Install it", delegate { Shell.Go("main", Shell.InstallGit); }, "Install Git, accepts its licence", "accepts its licence")));
            hint.Visibility = Shell.HasFolder ? Visibility.Collapsed : Visibility.Visible;      // it would be the one that is no good
            needs.Children.Remove(back);
            if (Shell.HasFolder) needs.Children.Add(back);
            bool ready = target.Problem == null && Shell.GitFound;
            get.IsEnabled = ready;
            get.Content = target.Existing ? "Use this folder" : "Get MKW100";
            Ui.Name(get, (string)get.Content);
            Ui.Write(beside, target.Problem != null ? "*First choose a folder above.*" : !Shell.GitFound ? "*First install Git above.*"
                : target.Existing ? "The window of that folder opens, and this one closes." : "MKW100 is downloaded from GitHub. Then you choose what you want to play.");
        }
    }
}
