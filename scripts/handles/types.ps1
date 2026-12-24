# Дескрипторы чужого процесса: сколько их, каких типов и какой код открыл оставшиеся. Подключается точкой.
# Процесс только читается, свои дескрипторы он не теряет и не получает.
Add-Type -TypeDefinition @'
using System; using System.Collections.Generic; using System.Runtime.InteropServices;
public static class HandleTypes {
    [DllImport("ntdll.dll")] static extern int NtQueryInformationProcess(IntPtr process, int what, IntPtr data, int size, IntPtr used);
    [DllImport("ntdll.dll")] static extern int NtSetInformationProcess(IntPtr process, int what, uint[] data, int size);
    [DllImport("ntdll.dll")] static extern int NtQueryObject(IntPtr handle, int what, IntPtr data, int size, IntPtr used);
    [DllImport("kernel32.dll")] static extern bool DuplicateHandle(IntPtr from, IntPtr handle, IntPtr to, out IntPtr copy, uint access, bool inherit, uint options);
    [DllImport("kernel32.dll")] static extern bool CloseHandle(IntPtr handle);
    [DllImport("kernel32.dll")] static extern IntPtr GetCurrentProcess();
    [DllImport("user32.dll")] public static extern int GetGuiResources(IntPtr process, int kind);

    // Имена всех типов по номеру (ObjectTypesInformation, раскладка x64): запас для типов, чей дескриптор не копируется.
    static Dictionary<int, string> TypeNames() {
        var names = new Dictionary<int, string>(); IntPtr data = Marshal.AllocHGlobal(1 << 16);
        try {
            if (NtQueryObject(IntPtr.Zero, 3, data, 1 << 16, IntPtr.Zero) < 0) return names;
            int count = Marshal.ReadInt32(data); long at = data.ToInt64() + 8;
            for (int i = 0; i < count; i++) {
                IntPtr p = new IntPtr(at); int length = Marshal.ReadInt16(p), max = Marshal.ReadInt16(p, 2);
                names[Marshal.ReadByte(p, 0x5A)] = Marshal.PtrToStringUni(Marshal.ReadIntPtr(p, 8), length / 2);
                at += 0x68 + ((max + 7) & ~7);
            }
            return names;
        } finally { Marshal.FreeHGlobal(data); }
    }
    static Dictionary<int, string> known;

    // Открытые сейчас: значение дескриптора и название типа (ProcessHandleInformation).
    public static Dictionary<long, string> Open(IntPtr process) {
        var open = new Dictionary<long, string>(); var names = new Dictionary<int, string>();
        IntPtr data = Marshal.AllocHGlobal(1 << 22), info = Marshal.AllocHGlobal(1024);
        try {
            if (NtQueryInformationProcess(process, 51, data, 1 << 22, IntPtr.Zero) < 0) return open;
            long total = Marshal.ReadInt64(data);
            for (long i = 0; i < total; i++) {
                IntPtr entry = new IntPtr(data.ToInt64() + 16 + i * 40), copy; int type = Marshal.ReadInt32(entry, 28); string name;
                if (!names.TryGetValue(type, out name)) {
                    if (known == null) known = TypeNames();
                    name = known.ContainsKey(type) ? known[type] : "тип " + type;
                    if (DuplicateHandle(process, Marshal.ReadIntPtr(entry), GetCurrentProcess(), out copy, 0, false, 2)) {
                        if (NtQueryObject(copy, 2, info, 1024, IntPtr.Zero) >= 0)
                            name = Marshal.PtrToStringUni(Marshal.ReadIntPtr(info, 8), Marshal.ReadInt16(info) / 2);
                        CloseHandle(copy);
                    }
                    names[type] = name;
                }
                open[Marshal.ReadInt64(entry)] = name;
            }
            return open;
        } finally { Marshal.FreeHGlobal(data); Marshal.FreeHGlobal(info); }
    }
    public static SortedDictionary<string, int> Count(IntPtr process) {
        var counts = new SortedDictionary<string, int>();
        foreach (string name in Open(process).Values) { int n; counts.TryGetValue(name, out n); counts[name] = n + 1; }
        return counts;
    }
    public static string Growth(SortedDictionary<string, int> before, SortedDictionary<string, int> after) {
        var parts = new List<string>();
        foreach (var pair in after) { int n; before.TryGetValue(pair.Key, out n); if (pair.Value != n) parts.Add(pair.Key + " " + (pair.Value - n).ToString("+0;-0")); }
        foreach (var pair in before) if (!after.ContainsKey(pair.Key)) parts.Add(pair.Key + " -" + pair.Value);
        return parts.Count == 0 ? "без изменений" : string.Join(", ", parts);
    }

    // Журнал открытий и закрытий, который Windows ведёт сама (то же, что !htrace в отладчике). Права администратора
    // не нужны. Пока он включён, закрытие неверного дескриптора вызывает исключение: только для разбора причины.
    const int Slots = 65536;
    public static int StartTrace(IntPtr process) { return NtSetInformationProcess(process, 32, new uint[] { 0, Slots }, 8); }
    public static int StopTrace(IntPtr process) { return NtSetInformationProcess(process, 32, null, 0); }
    // Открытые после StartTrace и до сих пор не закрытые: строки «число раз, тип, цепочка вызовов».
    // Модули задают начало, размер и имя файла: в отчёт попадают только имя и смещение.
    public static List<string> Held(IntPtr process, long[] starts, long[] sizes, string[] names) {
        int size = 16 + 160 * Slots; IntPtr data = Marshal.AllocHGlobal(size);
        try {
            Marshal.WriteInt64(data, 0);
            int status = NtQueryInformationProcess(process, 32, data, size, IntPtr.Zero);
            if (status < 0) return new List<string> { "журнал дескрипторов недоступен: 0x" + status.ToString("X8") };
            int total = Marshal.ReadInt32(data, 8); var open = Open(process);
            // Порядок записей в документации не описан: верен тот, при котором последняя запись открытого — открытие.
            var newestFirst = Last(data, total, true); var newestLast = Last(data, total, false);
            var last = Agree(data, newestFirst, open) >= Agree(data, newestLast, open) ? newestFirst : newestLast;
            var groups = new Dictionary<string, int>();
            foreach (var pair in open) {
                int index; if (!last.TryGetValue(pair.Key, out index)) continue;
                long entry = data.ToInt64() + 16 + 160L * index;
                if (Marshal.ReadInt32(new IntPtr(entry + 24)) != 1) continue;
                var frames = new List<string>();
                for (int i = 0; i < 16; i++) {
                    long at = Marshal.ReadInt64(new IntPtr(entry + 32 + i * 8)); if (at <= 0) continue;
                    string frame = "?";
                    for (int m = 0; m < starts.Length; m++) if (at >= starts[m] && at < starts[m] + sizes[m]) { frame = names[m] + "+" + (at - starts[m]).ToString("X"); break; }
                    frames.Add(frame);
                }
                string key = pair.Value + " | " + string.Join(" < ", frames); int n; groups.TryGetValue(key, out n); groups[key] = n + 1;
            }
            var lines = new List<KeyValuePair<string, int>>(groups);
            lines.Sort((a, b) => b.Value != a.Value ? b.Value.CompareTo(a.Value) : string.CompareOrdinal(a.Key, b.Key));
            var result = new List<string> { "записей журнала " + total + (total >= Slots ? " (начало вытеснено)" : "") };
            foreach (var line in lines) result.Add(line.Value + " | " + line.Key);
            return result;
        } finally { Marshal.FreeHGlobal(data); }
    }
    static Dictionary<long, int> Last(IntPtr data, int total, bool newestFirst) {
        var last = new Dictionary<long, int>();
        for (int i = 0; i < total; i++) {
            long handle = Marshal.ReadInt64(new IntPtr(data.ToInt64() + 16 + 160L * i));
            if (!newestFirst || !last.ContainsKey(handle)) last[handle] = i;
        }
        return last;
    }
    static int Agree(IntPtr data, Dictionary<long, int> last, Dictionary<long, string> open) {
        int agree = 0;
        foreach (var pair in last) {
            bool opened = Marshal.ReadInt32(new IntPtr(data.ToInt64() + 16 + 160L * pair.Value + 24)) == 1;
            if (opened == open.ContainsKey(pair.Key)) agree++;
        }
        return agree;
    }
}
'@
