using System;
using System.Threading.Tasks;
using System.Windows;
using System.Windows.Controls;

namespace Mkw100.Window
{
    // A page for a script with a window of its own: what it does, and one button that opens it.
    sealed class ToolPage : Page
    {
        readonly StackPanel messages = new StackPanel { Margin = new Thickness(0, 18, 0, 0) };
        readonly string key, buttonText;
        readonly bool python;
        readonly Button open;
        readonly TextBlock beside = Ui.Text("FootText", "");

        // key: the name of the page, and of what is under way while its window is open.
        public ToolPage(Shell shell, string key, string title, string[] words, string buttonText, bool python, Func<Task> work) : base(shell)
        {
            this.key = key;
            this.buttonText = buttonText;
            this.python = python;
            Body.Children.Add(Ui.Text("H1", title));
            foreach (string one in words)
            {
                TextBlock line = Ui.Text("P", one);
                line.Margin = new Thickness(0, 10, 0, 0);
                Body.Children.Add(line);
            }
            Body.Children.Add(messages);
            open = Ui.Button("BigButton", buttonText, delegate { Shell.Go(key, work); });
            SetFoot(open, beside);
            Main = open;
        }

        public override void Refresh()
        {
            bool busy = Shell.IsBusy(key), missing = python && !Shell.State.PythonOk;
            messages.Children.Clear();
            if (missing) messages.Children.Add(Ui.Row(Mark.Todo, "Python", "A free program that checks the codes. It is missing on this PC.",
                Ui.Button("Button", "Install it", delegate { Shell.Go("main", () => Shell.InstallTools(new[] { "python" })); }, null, "accepts its licence")));
            string message;
            if (Shell.ToolMessages.TryGetValue(key, out message)) messages.Children.Add(Ui.Row(Mark.Todo, "That did not work", message));
            open.Content = busy ? "Open" : buttonText;
            Ui.Name(open, busy ? buttonText + ", open now" : buttonText);
            open.IsEnabled = !busy && !missing;
            Ui.Write(beside, busy ? "It is open in a window of its own." : "");
        }
    }
}
