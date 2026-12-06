// VD Suite' Setup. build.ps1 compiles it twice: with the program inside as Setup, and without it as Uninstall.exe.
// It installs for the current user only, so it needs no administrator rights.
//   /silent          installs without a window
//   /dir=FOLDER      where to install
//   /noshortcuts     no shortcuts and no entry in Windows' app list, for tests
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Drawing;
using System.IO;
using System.IO.Compression;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Threading;
using System.Windows.Forms;
using Microsoft.Win32;

[assembly: AssemblyTitle("VD Suite Setup")]
[assembly: AssemblyProduct("VD Suite")]
[assembly: AssemblyCompany("asnreal")]
[assembly: AssemblyVersion("1.0.2.0")]

static class Setup
{
    const string Name = "VD Suite";
    const string Version = "1.0.2";
    const string Exe = "VD Suite.exe";
    const string Manifest = "installed-files.txt";
    const string UninstallKey = @"Software\Microsoft\Windows\CurrentVersion\Uninstall\VD Suite";
    const string RunKey = @"Software\Microsoft\Windows\CurrentVersion\Run";

    [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern IntPtr FindWindowW(string cls, string title);
    [DllImport("user32.dll")] static extern bool PostMessageW(IntPtr window, uint message, IntPtr w, IntPtr l);
    [DllImport("user32.dll")] static extern bool SetProcessDPIAware();

    static bool shortcuts = true;

    [STAThread]
    static int Main(string[] args)
    {
        SetProcessDPIAware();
        Application.EnableVisualStyles();
        bool silent = false;
        string dir = null, remove = null;
        foreach (string a in args)
        {
            if (a == "/silent") silent = true;
            else if (a == "/noshortcuts") shortcuts = false;
            else if (a.StartsWith("/dir=")) dir = a.Substring(5);
            else if (a.StartsWith("/remove=")) remove = a.Substring(8);
        }
        try
        {
            if (Payload() == null) return Uninstall(remove, silent);
            if (dir == null) dir = InstalledFolder() ?? Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "Programs", Name);
            if (silent) { Install(dir, false); return 0; }
            Application.Run(new Window(dir));
            return 0;
        }
        catch (Exception e)
        {
            if (silent) Console.Error.WriteLine(e.Message);
            else MessageBox.Show(e.Message, Name + " Setup", MessageBoxButtons.OK, MessageBoxIcon.Error);
            return 1;
        }
    }

    static Stream Payload() { return Assembly.GetExecutingAssembly().GetManifestResourceStream("payload.zip"); }

    // The version already installed, or null.
    static string InstalledVersion()
    {
        using (RegistryKey key = Registry.CurrentUser.OpenSubKey(UninstallKey))
            return key == null ? null : key.GetValue("DisplayVersion") as string;
    }

    static string InstalledFolder()
    {
        using (RegistryKey key = Registry.CurrentUser.OpenSubKey(UninstallKey))
            return key == null ? null : key.GetValue("InstallLocation") as string;
    }

    // Settings and presets belong to the user once they are there, so an update leaves them alone.
    static bool UsersOwn(string file)
    {
        return file == "VD Suite.ini" || file == "games.ini" || file.StartsWith("presets\\");
    }

    // A path that stays inside the folder, or an error.
    static string Inside(string root, string file)
    {
        string full = Path.GetFullPath(Path.Combine(root, file));
        if (!full.StartsWith(Path.GetFullPath(root).TrimEnd('\\') + "\\", StringComparison.OrdinalIgnoreCase))
            throw new InvalidDataException("The file list names a file outside the folder: " + file);
        return full;
    }

    static bool InUse(string file)
    {
        if (!File.Exists(file)) return false;
        try { using (File.Open(file, FileMode.Open, FileAccess.ReadWrite, FileShare.None)) return false; }
        catch (IOException) { return true; }
    }

    static void CloseApp(string dir)
    {
        string exe = Path.Combine(dir, Exe), timer = Path.Combine(dir, "VD 1v1s", "VD 1v1s.exe");
        for (int i = 0; i < 50; ++i)
        {
            if (!InUse(exe) && !InUse(timer)) return;
            // The same as Quit in its menu, so it saves first.
            IntPtr window = FindWindowW("VDSuiteMessages", null);
            if (window != IntPtr.Zero) PostMessageW(window, 0x10, IntPtr.Zero, IntPtr.Zero);
            Thread.Sleep(200);
        }
        throw new IOException("VD Suite is still open. Quit it from its icon next to the clock, then try again.");
    }

    public static void Install(string dir, bool desktop)
    {
        dir = Path.GetFullPath(dir);
        Directory.CreateDirectory(dir);
        CloseApp(dir);
        var files = new List<string>();
        using (var zip = new ZipArchive(Payload(), ZipArchiveMode.Read))
            foreach (ZipArchiveEntry entry in zip.Entries)
            {
                string file = entry.FullName.Replace('/', '\\');
                if (file.EndsWith("\\")) continue;
                string to = Inside(dir, file);
                if (!UsersOwn(file)) files.Add(file);
                else if (File.Exists(to)) continue;
                Directory.CreateDirectory(Path.GetDirectoryName(to));
                entry.ExtractToFile(to, true);
            }
        files.Add(Manifest);
        File.WriteAllLines(Path.Combine(dir, Manifest), files.ToArray());
        if (!shortcuts) return;

        Shortcut(Environment.SpecialFolder.Programs, dir);
        if (desktop) Shortcut(Environment.SpecialFolder.DesktopDirectory, dir);
        using (RegistryKey key = Registry.CurrentUser.CreateSubKey(UninstallKey))
        {
            key.SetValue("DisplayName", Name);
            key.SetValue("DisplayVersion", Version);
            key.SetValue("Publisher", "asnreal");
            key.SetValue("DisplayIcon", Path.Combine(dir, Exe));
            key.SetValue("InstallLocation", dir);
            key.SetValue("UninstallString", "\"" + Path.Combine(dir, "Uninstall.exe") + "\"");
            key.SetValue("URLInfoAbout", "https://github.com/asnreal/VD-Suite");
            key.SetValue("NoModify", 1);
            key.SetValue("NoRepair", 1);
        }
    }

    static string ShortcutPath(Environment.SpecialFolder place) { return Path.Combine(Environment.GetFolderPath(place), Name + ".lnk"); }

    static void Shortcut(Environment.SpecialFolder place, string dir)
    {
        Type type = Type.GetTypeFromProgID("WScript.Shell");
        object shell = Activator.CreateInstance(type);
        object link = type.InvokeMember("CreateShortcut", BindingFlags.InvokeMethod, null, shell, new object[] { ShortcutPath(place) });
        Type t = link.GetType();
        t.InvokeMember("TargetPath", BindingFlags.SetProperty, null, link, new object[] { Path.Combine(dir, Exe) });
        t.InvokeMember("WorkingDirectory", BindingFlags.SetProperty, null, link, new object[] { dir });
        t.InvokeMember("Save", BindingFlags.InvokeMethod, null, link, null);
    }

    static int Uninstall(string dir, bool silent)
    {
        string self = Assembly.GetExecutingAssembly().Location;
        if (dir == null)
        {
            dir = Path.GetDirectoryName(self);
            if (!File.Exists(Path.Combine(dir, Manifest))) throw new FileNotFoundException("VD Suite is not installed in this folder.");
            if (!silent && MessageBox.Show("Remove VD Suite from this PC?\n\nYour presets and settings stay in its folder.", Name, MessageBoxButtons.YesNo,
                                           MessageBoxIcon.Question) != DialogResult.Yes) return 0;
            // A program cannot delete itself, so a copy in the temporary folder does the rest.
            string copy = Path.Combine(Path.GetTempPath(), "VD-Suite-Uninstall.exe");
            File.Copy(self, copy, true);
            Process p = Process.Start(copy, "\"/remove=" + dir + "\"" + (silent ? " /silent" : "") + (shortcuts ? "" : " /noshortcuts"));
            return 0;
        }
        string list = Path.Combine(dir, Manifest);
        if (!File.Exists(list)) throw new FileNotFoundException("VD Suite is not installed in " + dir + ".");
        CloseApp(dir);
        Thread.Sleep(1000);
        foreach (string file in File.ReadAllLines(list))
            if (file.Length > 0) Delete(Inside(dir, file));
        foreach (string file in new[] { "VD Suite.log", "VD Suite.old.log", "VD Suite.previous.log", "unishade.lock", "setup.lock" })
            Delete(Path.Combine(dir, file));
        string cache = Path.Combine(dir, "cache");
        if (Directory.Exists(cache)) Directory.Delete(cache, true);
        RemoveEmpty(dir);
        if (shortcuts)
        {
            Delete(ShortcutPath(Environment.SpecialFolder.Programs));
            Delete(ShortcutPath(Environment.SpecialFolder.DesktopDirectory));
            Registry.CurrentUser.DeleteSubKeyTree(UninstallKey, false);
            using (RegistryKey run = Registry.CurrentUser.OpenSubKey(RunKey, true))
                if (run != null) run.DeleteValue(Name, false);
        }
        if (!silent) MessageBox.Show("VD Suite was removed.", Name, MessageBoxButtons.OK, MessageBoxIcon.Information);
        return 0;
    }

    static void Delete(string file)
    {
        if (File.Exists(file)) File.Delete(file);
    }

    static void RemoveEmpty(string dir)
    {
        foreach (string sub in Directory.GetDirectories(dir)) RemoveEmpty(sub);
        if (Directory.GetFileSystemEntries(dir).Length == 0) Directory.Delete(dir);
    }

    sealed class Window : Form
    {
        readonly TextBox folder = new TextBox();
        readonly CheckBox desktop = new CheckBox();
        readonly Button browse = new Button(), go = new Button();
        readonly Label note = new Label();
        bool done, updating;

        public Window(string dir)
        {
            AutoScaleDimensions = new SizeF(96, 96);
            AutoScaleMode = AutoScaleMode.Dpi;
            Text = "VD Suite Setup";
            Icon = Icon.ExtractAssociatedIcon(Assembly.GetExecutingAssembly().Location);
            ClientSize = new Size(460, 235);
            FormBorderStyle = FormBorderStyle.FixedSingle;
            MaximizeBox = false;
            StartPosition = FormStartPosition.CenterScreen;
            BackColor = Color.FromArgb(17, 17, 22);
            ForeColor = Color.White;
            Font = new Font("Segoe UI", 9.75f);

            var title = new Label { Text = "VD Suite", Font = new Font("Segoe UI Semibold", 20f), Location = new Point(20, 14), AutoSize = true };
            note.Text = "Brighter, clearer maps for Violence District.";
            note.SetBounds(24, 60, 412, 40);
            note.ForeColor = Color.Silver;
            folder.Text = dir;
            folder.SetBounds(24, 108, 320, 26);
            browse.Text = "Browse";
            browse.SetBounds(354, 106, 82, 29);
            desktop.Text = "Add a Desktop shortcut";
            desktop.Checked = true;
            desktop.SetBounds(24, 146, 300, 26);
            go.Text = "Install";
            // Over an installed VD Suite, this is an update, which keeps everything the user made.
            string installed = InstalledVersion();
            if (installed != null && Directory.Exists(dir))
            {
                updating = true;
                go.Text = "Update";
                note.Text = "VD Suite " + installed + " is installed. Updating to " + Version + " keeps your presets, settings and added maps.";
                desktop.Checked = File.Exists(ShortcutPath(Environment.SpecialFolder.DesktopDirectory));
            }
            go.SetBounds(316, 186, 120, 34);
            go.BackColor = Color.FromArgb(150, 20, 30);
            foreach (Button b in new[] { browse, go }) { b.FlatStyle = FlatStyle.Flat; b.FlatAppearance.BorderSize = b == go ? 0 : 1; }
            Controls.AddRange(new Control[] { title, note, folder, browse, desktop, go });
            AcceptButton = go;
            browse.Click += delegate
            {
                using (var pick = new FolderBrowserDialog())
                    if (pick.ShowDialog(this) == DialogResult.OK) folder.Text = Path.Combine(pick.SelectedPath, Name);
            };
            go.Click += delegate { Go(); };
        }

        void Go()
        {
            if (done)
            {
                Process.Start(new ProcessStartInfo(Path.Combine(folder.Text, Exe)) { WorkingDirectory = folder.Text });
                Close();
                return;
            }
            go.Enabled = browse.Enabled = folder.Enabled = desktop.Enabled = false;
            note.Text = "Installing...";
            Refresh();
            try
            {
                Install(folder.Text, desktop.Checked);
                done = true;
                go.Text = "Open";
                note.Text = updating ? "Updated to " + Version + ". Your presets and settings are kept." : "Installed. Start the game and press Home for the menu.";
            }
            catch (Exception e)
            {
                note.Text = e.Message;
                browse.Enabled = folder.Enabled = desktop.Enabled = true;
            }
            go.Enabled = true;
        }
    }
}
