using System;
using System.Collections;
using System.Collections.Generic;
using System.Globalization;
using System.Web.Script.Serialization;

namespace Mkw100.Window
{
    // Reads what the job script sends. Nothing here throws: a missing or odd value is a missing value.
    static class Json
    {
        public static Dictionary<string, object> Read(string text)
        {
            try { return Serializer().DeserializeObject(text) as Dictionary<string, object>; }
            catch (Exception) { return null; }
        }

        public static string Write(object value) { return Serializer().Serialize(value); }

        static JavaScriptSerializer Serializer() { return new JavaScriptSerializer { MaxJsonLength = int.MaxValue }; }

        static object Get(Dictionary<string, object> from, string name)
        {
            object value;
            return from != null && from.TryGetValue(name, out value) ? value : null;
        }

        public static string Text(Dictionary<string, object> from, string name)
        {
            object value = Get(from, name);
            if (value == null || value is IDictionary || (value is IEnumerable && !(value is string))) return null;
            string text = Convert.ToString(value, CultureInfo.InvariantCulture).Trim();
            return text.Length == 0 ? null : text;
        }

        public static bool Flag(Dictionary<string, object> from, string name, bool missing)
        {
            object value = Get(from, name);
            if (value is bool) return (bool)value;
            string text = Text(from, name);
            if (text == null) return missing;
            if (text.Equals("true", StringComparison.OrdinalIgnoreCase) || text.Equals("on", StringComparison.OrdinalIgnoreCase)) return true;
            if (text.Equals("false", StringComparison.OrdinalIgnoreCase) || text.Equals("off", StringComparison.OrdinalIgnoreCase)) return false;
            double number;
            return double.TryParse(text, NumberStyles.Float, CultureInfo.InvariantCulture, out number) ? number != 0 : missing;
        }

        public static double? Number(Dictionary<string, object> from, string name)
        {
            string text = Text(from, name);
            double number;
            if (text == null || !double.TryParse(text, NumberStyles.Float, CultureInfo.InvariantCulture, out number)) return null;
            return double.IsNaN(number) || double.IsInfinity(number) ? (double?)null : number;
        }

        public static Dictionary<string, object> Part(Dictionary<string, object> from, string name)
        {
            return Get(from, name) as Dictionary<string, object>;
        }

        // PowerShell writes a list with one entry as the entry alone, so that counts as a list too.
        static IEnumerable<object> Items(Dictionary<string, object> from, string name)
        {
            object value = Get(from, name);
            if (value == null) yield break;
            if (value is string || value is IDictionary || !(value is IEnumerable)) { yield return value; yield break; }
            foreach (object item in (IEnumerable)value) if (item != null) yield return item;
        }

        public static List<Dictionary<string, object>> Parts(Dictionary<string, object> from, string name)
        {
            var found = new List<Dictionary<string, object>>();
            foreach (object item in Items(from, name))
            {
                var part = item as Dictionary<string, object>;
                if (part != null) found.Add(part);
            }
            return found;
        }

        public static List<string> Texts(Dictionary<string, object> from, string name)
        {
            var found = new List<string>();
            foreach (object item in Items(from, name))
            {
                string text = item is IDictionary ? null : Convert.ToString(item, CultureInfo.InvariantCulture).Trim();
                if (!string.IsNullOrEmpty(text)) found.Add(text);
            }
            return found;
        }

        // A number, or a list whose entries are counted.
        public static int Count(Dictionary<string, object> from, string name)
        {
            object value = Get(from, name);
            if (value is bool) return (bool)value ? 1 : 0;
            if (value is IEnumerable && !(value is string) && !(value is IDictionary)) return Texts(from, name).Count + Parts(from, name).Count;
            if (value is IDictionary) return 1;
            double? number = Number(from, name);
            return number.HasValue && number.Value > 0 ? (int)Math.Min(number.Value, int.MaxValue) : 0;
        }
    }
}
