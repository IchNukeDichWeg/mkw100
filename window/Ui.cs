using System;
using System.Collections.Generic;
using System.IO;
using System.Reflection;
using System.Text;
using System.Windows;
using System.Windows.Automation;
using System.Windows.Controls;
using System.Windows.Documents;
using System.Windows.Markup;
using System.Windows.Media;
using System.Windows.Shapes;
using Path = System.Windows.Shapes.Path;

namespace Mkw100.Window
{
    enum Mark { None, Ok, Todo }

    // The small parts that the pages are made of. Their looks are in Styles.xaml.
    static class Ui
    {
        // The XAML files are inside the program, and csc.exe can't compile them, so they are read when it starts.
        public static object Load(string name)
        {
            using (Stream stream = Assembly.GetExecutingAssembly().GetManifestResourceStream(name)) return XamlReader.Load(stream);
        }

        public static Style Style(string name) { return (Style)Application.Current.FindResource(name); }
        public static Brush Brush(string name) { return (Brush)Application.Current.FindResource(name); }

        // *stars* make a part bright and bold.
        public static void Write(TextBlock block, string text)
        {
            block.Inlines.Clear();
            string[] parts = (text ?? "").Split('*');
            for (int i = 0; i < parts.Length; i++)
            {
                if (parts[i].Length == 0) continue;
                var run = new Run(parts[i]);
                if (i % 2 == 1) { run.FontWeight = FontWeights.Bold; run.Foreground = Brush("Bright"); }
                block.Inlines.Add(run);
            }
        }

        public static TextBlock Text(string style, string text)
        {
            var block = new TextBlock { Style = Style(style) };
            Write(block, text);
            return block;
        }

        // A second, smaller line in the button says what a click agrees to.
        public static Button Button(string style, string text, Action click, string name = null, string under = null)
        {
            var button = new Button { Style = Style(style), Content = text };
            if (under != null)
            {
                var lines = new StackPanel();
                lines.Children.Add(new TextBlock { Text = text, HorizontalAlignment = HorizontalAlignment.Center });
                bool yellow = style == "MiddleButton";
                lines.Children.Add(new TextBlock { Text = under, FontSize = 12, FontWeight = FontWeights.Normal, Foreground = Brush(yellow ? "OnYellow" : "Soft"), HorizontalAlignment = HorizontalAlignment.Center });
                button.Content = lines;
                button.Padding = yellow ? new Thickness(30, 5, 30, 6) : new Thickness(15, 5, 15, 6);
            }
            Name(button, name ?? (under == null ? text : text + ", " + under));
            button.Click += delegate { click(); };
            return button;
        }

        public static void Name(DependencyObject control, string name) { AutomationProperties.SetName(control, name); }

        static FrameworkElement Icon(Mark mark, double size)
        {
            var icon = new Grid { Width = size, Height = size, VerticalAlignment = VerticalAlignment.Center };
            icon.Children.Add(new Ellipse { Fill = Brush(mark == Mark.Ok ? "Good" : "Warn") });
            if (mark == Mark.Ok)
                icon.Children.Add(new Path { Data = Geometry.Parse("M0,4 L3.3,7.3 L9.5,0"), Stroke = Brush("OnGood"), StrokeThickness = 2, Stretch = Stretch.Uniform,
                    Width = size * 0.44, HorizontalAlignment = HorizontalAlignment.Center, VerticalAlignment = VerticalAlignment.Center });
            else icon.Children.Add(Sign(Brush("OnWarn"), size * 0.5));
            return icon;
        }

        // An exclamation mark, drawn: as a letter it never sits quite in the middle.
        static FrameworkElement Sign(Brush brush, double height)
        {
            return new Path { Data = Geometry.Parse("M0,0 L2.4,0 L2.1,6.2 L0.3,6.2 Z M0,8.6 a1.2,1.2 0 1 0 2.4,0 a1.2,1.2 0 1 0 -2.4,0"), Fill = brush, Stretch = Stretch.Uniform,
                Height = height, HorizontalAlignment = HorizontalAlignment.Center, VerticalAlignment = VerticalAlignment.Center };
        }

        public static FrameworkElement ErrorSign()
        {
            var sign = new Grid { Width = 54, Height = 54, Margin = new Thickness(0, 0, 18, 0) };
            sign.Children.Add(new Ellipse { Fill = new SolidColorBrush(Color.FromRgb(0x6B, 0x24, 0x30)) });
            sign.Children.Add(Sign(new SolidColorBrush(Color.FromRgb(0xFF, 0xD9, 0xDE)), 23));
            return sign;
        }

        // A card: an optional mark, a line, a smaller line under it, and buttons on the right.
        public static Border Row(Mark mark, string title, string small, params FrameworkElement[] right)
        {
            var row = new Grid();
            row.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto });
            row.ColumnDefinitions.Add(new ColumnDefinition());
            row.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto });
            if (mark != Mark.None)
            {
                FrameworkElement icon = Icon(mark, 24);
                icon.Margin = new Thickness(0, 0, 14, 0);
                row.Children.Add(icon);
            }
            var words = new StackPanel { VerticalAlignment = VerticalAlignment.Center };
            words.Children.Add(new TextBlock { Text = title, TextWrapping = TextWrapping.Wrap, Foreground = Brush("Ink") });
            if (!string.IsNullOrEmpty(small)) words.Children.Add(new TextBlock { Text = small, Style = Style("Small") });
            Grid.SetColumn(words, 1);
            row.Children.Add(words);
            var buttons = new StackPanel { Orientation = Orientation.Horizontal, VerticalAlignment = VerticalAlignment.Center };
            foreach (FrameworkElement one in right)
            {
                if (one == null) continue;
                one.Margin = new Thickness(buttons.Children.Count == 0 ? 14 : 8, 0, 0, 0);
                buttons.Children.Add(one);
            }
            Grid.SetColumn(buttons, 2);
            row.Children.Add(buttons);
            return new Border { Background = Brush("Card"), CornerRadius = new CornerRadius(9), Padding = new Thickness(16, 10, 16, 11), MinHeight = 62,
                Margin = new Thickness(0, 0, 0, 7), Child = row };
        }

        public static Border Tag(string text, bool good)
        {
            return new Border
            {
                CornerRadius = new CornerRadius(11), Padding = new Thickness(10, 3, 10, 4), VerticalAlignment = VerticalAlignment.Center,
                Background = new SolidColorBrush(good ? Color.FromRgb(0x23, 0x40, 0x2C) : Color.FromRgb(0x4A, 0x3A, 0x14)),
                Child = new TextBlock { Text = text, FontSize = 12, Foreground = good ? new SolidColorBrush(Color.FromRgb(0xA8, 0xEB, 0xBF)) : Brush("Warning") }
            };
        }

        // One step of the working page: done, under way, or still to come.
        public static FrameworkElement Step(string title, bool done, bool now)
        {
            var line = new DockPanel { Margin = new Thickness(0, 0, 20, 8) };
            FrameworkElement icon = done ? Icon(Mark.Ok, 20) : new Ellipse
            {
                Width = 20, Height = 20, StrokeThickness = 2, Stroke = Brush(now ? "Yellow" : "Line"),
                Fill = now ? new SolidColorBrush(Color.FromArgb(0x55, 0xFF, 0xC5, 0x3D)) : Brushes.Transparent
            };
            icon.Margin = new Thickness(0, 0, 10, 0);
            line.Children.Add(icon);
            var words = new TextBlock { Text = title, TextWrapping = TextWrapping.Wrap, VerticalAlignment = VerticalAlignment.Center, Foreground = Brush(now ? "Bright" : "Soft") };
            if (now) words.FontWeight = FontWeights.SemiBold;
            Name(words, title + (done ? ", done" : now ? ", under way" : ", still to come"));
            line.Children.Add(words);
            return line;
        }

        public static T Find<T>(DependencyObject root, Predicate<T> wanted) where T : DependencyObject
        {
            foreach (T one in All<T>(root)) if (wanted(one)) return one;
            return null;
        }

        // Everything of a kind that is on the page, in the order of the page, without what is hidden.
        public static IEnumerable<T> All<T>(DependencyObject root) where T : DependencyObject
        {
            var open = new Stack<DependencyObject>();
            open.Push(root);
            while (open.Count > 0)
            {
                DependencyObject at = open.Pop();
                if (at is UIElement && ((UIElement)at).Visibility != Visibility.Visible) continue;
                if (at is T) yield return (T)at;
                var inside = new List<DependencyObject>();
                foreach (object child in LogicalTreeHelper.GetChildren(at)) if (child is DependencyObject) inside.Add((DependencyObject)child);
                for (int i = inside.Count - 1; i >= 0; i--) open.Push(inside[i]);
            }
        }

        // The words on a page, for tests.
        public static string Words(DependencyObject root)
        {
            var all = new StringBuilder();
            foreach (FrameworkElement one in All<FrameworkElement>(root))
            {
                if (one is TextBlock) all.Append(new TextRange(((TextBlock)one).ContentStart, ((TextBlock)one).ContentEnd).Text).Append('\n');
                else if (one is ContentControl && ((ContentControl)one).Content is string) all.Append((string)((ContentControl)one).Content).Append('\n');
                else if (one is TextBox) all.Append(((TextBox)one).Text).Append('\n');
            }
            return all.ToString();
        }
    }
}
