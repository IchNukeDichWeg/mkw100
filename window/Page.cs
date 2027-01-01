using System;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Media;

namespace Mkw100.Window
{
    // A page: a body that scrolls when the window is small, and a foot with the buttons that always stays in sight.
    abstract class Page
    {
        protected readonly Shell Shell;
        protected readonly StackPanel Body = new StackPanel { Margin = new Thickness(30, 22, 30, 6) };
        protected readonly ScrollViewer Scroll;
        protected readonly Border Foot = new Border { Padding = new Thickness(30, 11, 30, 24), BorderThickness = new Thickness(0, 1, 0, 0), BorderBrush = Brushes.Transparent, Visibility = Visibility.Collapsed };
        public readonly Grid Root = new Grid();
        Button main;

        protected Page(Shell shell)
        {
            Shell = shell;
            Root.RowDefinitions.Add(new RowDefinition());
            Root.RowDefinitions.Add(new RowDefinition { Height = GridLength.Auto });
            Scroll = new ScrollViewer { Style = Ui.Style("Scroll"), Content = Body };
            Root.Children.Add(Scroll);
            // A line over the foot says that the page goes on below it.
            Scroll.ScrollChanged += delegate { Foot.BorderBrush = Scroll.VerticalOffset < Scroll.ScrollableHeight - 1 ? Ui.Brush("Raised") : Brushes.Transparent; };
            Grid.SetRow(Foot, 1);
            Root.Children.Add(Foot);
        }

        // Brings the page up to date with the shell.
        public abstract void Refresh();

        // The button that Enter presses.
        protected Button Main
        {
            get { return main; }
            set
            {
                if (main != null) main.IsDefault = false;
                main = value;
                if (main != null) main.IsDefault = true;
            }
        }

        protected void SetFoot(params UIElement[] buttons)
        {
            Foot.Visibility = Visibility.Visible;
            var line = new WrapPanel { Margin = new Thickness(0, -8, 0, 0) };
            foreach (UIElement one in buttons)
            {
                if (one == null) continue;
                ((FrameworkElement)one).Margin = new Thickness(0, 8, 14, 0);
                line.Children.Add(one);
            }
            Foot.Child = line;
        }

        // A big button and a few words beside it that use the rest of the width.
        protected void SetFoot(Button button, TextBlock beside)
        {
            Foot.Visibility = Visibility.Visible;
            var line = new DockPanel();
            DockPanel.SetDock(button, Dock.Left);
            beside.Margin = new Thickness(18, 0, 0, 0);
            line.Children.Add(button);
            line.Children.Add(beside);
            Foot.Child = line;
        }

        public void ScrollBy(double pages) { Scroll.ScrollToVerticalOffset(Scroll.VerticalOffset + pages * Scroll.ViewportHeight * 0.9); }
        public void ScrollToTop() { Scroll.ScrollToTop(); }
    }

    // While the PC is looked at, for a second or two.
    sealed class WaitPage : Page
    {
        readonly TextBlock text = Ui.Text("P", "");

        public WaitPage(Shell shell) : base(shell)
        {
            Body.Children.Add(Ui.Text("H1", "One moment"));
            text.Margin = new Thickness(0, 10, 0, 0);
            Body.Children.Add(text);
        }

        public override void Refresh() { Ui.Write(text, Shell.Waiting); }
    }
}
