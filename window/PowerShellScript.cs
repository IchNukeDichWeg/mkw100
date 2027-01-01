using System;
using System.Collections.Generic;
using System.IO;
using System.Text;

namespace Mkw100.Window
{
    // How Windows PowerShell 5.1 is called for a script.
    static class PowerShellScript
    {
        static string Program
        {
            get { return Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.System), @"WindowsPowerShell\v1.0\powershell.exe"); }
        }

        static readonly string[] Always = { "-NoProfile", "-ExecutionPolicy", "Bypass" };

        // The job scripts: they set their own output to UTF-8.
        public static ChildProcess Job(string script, IList<string> arguments, Action<string> line, Action<int, string> ended)
        {
            // PowerShell takes [ ] and ` in the path after -File for wildcards, and may even start a script of another folder.
            if (script.IndexOfAny(new[] { '[', ']', '`' }) >= 0) return InItsFolder(script, arguments, true, "", line, ended);
            var all = new List<string>(Always) { "-File", script };
            all.AddRange(arguments);
            return new ChildProcess(Program, all, Path.GetDirectoryName(script), null, true, line, ended);
        }

        // The older scripts with a window of their own: their text is made UTF-8 from outside, and what they start stays.
        public static ChildProcess Tool(string script, IList<string> arguments, Action<string> line, Action<int, string> ended)
        {
            return InItsFolder(script, arguments, false, "[Console]::OutputEncoding = New-Object Text.UTF8Encoding $false; ", line, ended);
        }

        // No path or value is part of the command's text, so no quote or bracket in them can change it.
        static ChildProcess InItsFolder(string script, IList<string> arguments, bool wholeTree, string before, Action<string> line, Action<int, string> ended)
        {
            var environment = new Dictionary<string, string>();
            environment["MKW100_SCRIPT_FOLDER"] = Path.GetDirectoryName(script);
            var text = new StringBuilder(before);
            text.Append("Set-Location -LiteralPath $env:MKW100_SCRIPT_FOLDER; $global:LASTEXITCODE = 0; & .\\").Append(Path.GetFileName(script));
            for (int i = 0; i < arguments.Count; i++)
            {
                if (arguments[i].StartsWith("-", StringComparison.Ordinal)) { text.Append(' ').Append(arguments[i]); continue; }
                string name = "MKW100_ARGUMENT_" + i;
                environment[name] = arguments[i];
                text.Append(" $env:").Append(name);
            }
            // The code of a program inside the script must not count as the script's own.
            text.Append("; if ($?) { exit 0 }; if ($LASTEXITCODE) { exit $LASTEXITCODE }; exit 1");
            var all = new List<string>(Always) { "-Command", text.ToString() };
            return new ChildProcess(Program, all, null, environment, wholeTree, line, ended);
        }
    }
}
