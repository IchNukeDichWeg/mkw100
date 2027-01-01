using System;
using System.IO;
using System.Text;
using System.Text.RegularExpressions;

namespace Mkw100.Window
{
    // The window's own part of "Copy report", and all of it when the job script can't make one.
    static class Report
    {
        const int Most = 60 * 1024;

        public static string Build(string fromScript, string version, string what, Log log)
        {
            var text = new StringBuilder();
            if (string.IsNullOrEmpty(fromScript))
                text.Append("MKW100 ").Append(version).Append(", window only (no report from the folder)\r\n").Append(Environment.OSVersion.VersionString).Append("\r\n");
            else text.Append(fromScript.TrimEnd()).Append("\r\n");
            if (!string.IsNullOrEmpty(what)) text.Append("\r\nIn the window:\r\n").Append(what.TrimEnd()).Append("\r\n");
            string end = log == null ? "" : log.Last(60);
            if (end.Length > 0) text.Append("\r\nLast lines:\r\n").Append(end).Append("\r\n");
            string all = Clean(text.ToString());
            return all.Length <= Most ? all : all.Substring(0, Most / 3) + "\r\n[...]\r\n" + all.Substring(all.Length - Most * 2 / 3 + 20);
        }

        // Same idea as Hide-Private in stage-files.ps1: no user folder, no names, no mail and server addresses.
        public static string Clean(string text)
        {
            string own = Environment.GetFolderPath(Environment.SpecialFolder.UserProfile).TrimEnd('\\');
            if (own.Length > 3)
            {
                string pattern = Regex.Replace(Regex.Escape(own).Replace(@"\\", @"[\\/]+"), "^([A-Za-z]):", @"$1\$$?:");
                text = Regex.Replace(text, pattern + @"(?=$|[\\/:;,""'\s)\]])", "%USERPROFILE%", RegexOptions.IgnoreCase | RegexOptions.Multiline);
            }
            text = Regex.Replace(text, @"(?i)((?:[a-z]\$?:|/[a-z])[\\/]+Users[\\/]+)(?!Public[\\/])[^\\/:;,""'\r\n]+", "$1(you)");
            foreach (string name in new[] { Environment.UserName, Environment.MachineName })
                // "PC" as a name would take parts of normal sentences away; in a path it is gone already.
                if (name.Trim().Length >= 3) text = Regex.Replace(text, "(?<![A-Za-z0-9])" + Regex.Escape(name.Trim()) + "(?![A-Za-z0-9])", "(hidden)", RegexOptions.IgnoreCase);
            text = Regex.Replace(text, @"(?<![A-Za-z0-9._%+-])[A-Za-z0-9._%+-]{1,64}@[A-Za-z0-9-]{1,63}(\.[A-Za-z0-9-]{1,63})+", "(mail address)");
            return Regex.Replace(text, @"(?<![\d.])(?:\d{1,3}\.){3}\d{1,3}(?::\d+)?(?![\d.])", "(server address)");
        }

        // The unexpected: kind, sentence and place, for the report only.
        public static string Describe(Exception e)
        {
            var text = new StringBuilder();
            for (Exception at = e; at != null; at = at.InnerException) text.Append(at.GetType().Name).Append(": ").Append(at.Message).Append("\r\n").Append(at.StackTrace).Append("\r\n");
            return text.ToString();
        }

        public static void Save(string file, string text) { File.WriteAllText(file, text, new UTF8Encoding(true)); }
    }
}
