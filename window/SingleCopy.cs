using System;
using System.Runtime.InteropServices;
using System.Security.Cryptography;
using System.Text;
using System.Threading;

namespace Mkw100.Window
{
    // One window for one MKW100 folder. A second start only brings the first window to the front.
    sealed class SingleCopy : IDisposable
    {
        readonly EventWaitHandle show;
        readonly RegisteredWaitHandle waiting;

        SingleCopy(EventWaitHandle show, Action onShow)
        {
            this.show = show;
            waiting = ThreadPool.RegisterWaitForSingleObject(show, delegate { onShow(); }, null, Timeout.Infinite, false);
        }

        // Null when this folder has a window already; it was told to come to the front.
        public static SingleCopy Take(string folder, Action onShow)
        {
            bool first;
            var show = new EventWaitHandle(false, EventResetMode.AutoReset, Name(folder), out first);
            if (first) return new SingleCopy(show, onShow);
            AllowSetForegroundWindow(-1);   // without this Windows only lets the other window blink
            show.Set();
            show.Dispose();
            return null;
        }

        static string Name(string folder)
        {
            using (var sha = SHA256.Create())
            {
                byte[] hash = sha.ComputeHash(Encoding.UTF8.GetBytes((folder ?? "").TrimEnd('\\').ToUpperInvariant()));
                return @"Local\MKW100-window-" + BitConverter.ToString(hash, 0, 8).Replace("-", "");
            }
        }

        public void Dispose()
        {
            waiting.Unregister(null);
            show.Dispose();
        }

        [DllImport("user32.dll")]
        static extern bool AllowSetForegroundWindow(int process);
    }
}
