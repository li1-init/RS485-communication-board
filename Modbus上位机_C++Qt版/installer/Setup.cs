using System;
using System.Diagnostics;
using System.Drawing;
using System.IO;
using System.IO.Compression;
using System.Reflection;
using System.Threading;
using System.Windows.Forms;
using Microsoft.Win32;

// RS485 / Modbus RTU 上位机 —— 单文件安装程序（纯托管，.NET Framework 4.x）
internal static class SetupProgram
{
    internal const string AppDisplayName = "RS485 / Modbus RTU 上位机";
    internal const string UninstallDisplayName = "RS485 Modbus Monitor";
    internal const string ShortcutName = "RS485 Modbus 上位机";
    internal const string ProgramFolderName = "RS485 Modbus Monitor";
    internal const string ExeName = "ModbusMonitor.exe";
    internal const string UninstallerName = "卸载 RS485 Modbus 上位机.exe";
    internal const string RegKey = @"Software\Microsoft\Windows\CurrentVersion\Uninstall\RS485ModbusMonitor";

    [STAThread]
    private static void Main(string[] args)
    {
        Application.EnableVisualStyles();
        Application.SetCompatibleTextRenderingDefault(false);
        try
        {
            bool silent = false;
            string silentTarget = null;
            foreach (string arg in args)
            {
                if (string.Equals(arg, "/S", StringComparison.OrdinalIgnoreCase)
                    || string.Equals(arg, "--silent", StringComparison.OrdinalIgnoreCase))
                    silent = true;
                else if (arg.StartsWith("/D=", StringComparison.OrdinalIgnoreCase))
                    silentTarget = arg.Substring(3).Trim('"');
            }
            if (silent)
            {
                int code = InstallerCore.RunSilent(silentTarget ?? InstallerCore.DefaultInstallPath(), false);
                Environment.Exit(code);
                return;
            }

            using (var form = new SetupForm())
            {
                Application.Run(form);
                if (form.LaunchAfter)
                {
                    try
                    {
                        Process.Start(new ProcessStartInfo
                        {
                            FileName = Path.Combine(form.InstallPath, ExeName),
                            WorkingDirectory = form.InstallPath,
                            UseShellExecute = true
                        });
                    }
                    catch { }
                }
            }
        }
        catch (Exception ex)
        {
            MessageBox.Show("安装程序遇到错误：\r\n\r\n" + ex.Message,
                AppDisplayName + " 安装程序", MessageBoxButtons.OK, MessageBoxIcon.Error);
        }
    }
}

internal static class InstallerCore
{
    public static string DefaultInstallPath()
    {
        return Path.Combine(
            Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),
            @"Programs\RS485 Modbus Monitor");
    }

    /// <summary>执行安装；返回 0 表示成功。</summary>
    public static int Run(string target, Action<int, string> progress)
    {
        string staging = null;
        string backup = null;
        bool installedNew = false;
        try
        {
            target = Path.GetFullPath(target);
            string pathRoot = Path.GetPathRoot(target);
            if (String.Equals(
                    target.TrimEnd(Path.DirectorySeparatorChar,
                                   Path.AltDirectorySeparatorChar),
                    pathRoot.TrimEnd(Path.DirectorySeparatorChar,
                                     Path.AltDirectorySeparatorChar),
                    StringComparison.OrdinalIgnoreCase))
            {
                throw new InvalidOperationException("不能直接安装到磁盘根目录。");
            }
            string parent = Path.GetDirectoryName(target);
            if (progress != null) progress(5, "正在准备目标文件夹…");
            Directory.CreateDirectory(parent);
            if (!StopRunningApp(target))
                throw new InvalidOperationException(
                    "无法安全关闭正在运行的软件，请先手动关闭程序后再安装。");

            string suffix = Guid.NewGuid().ToString("N");
            staging = target + ".staging-" + suffix;
            backup = target + ".backup-" + suffix;
            Directory.CreateDirectory(staging);

            if (progress != null) progress(15, "正在释放并校验程序文件…");
            ExtractArchiveResource("Payload.zip", staging);

            if (progress != null) progress(70, "正在配置卸载程序…");
            string stagedExe = Path.Combine(staging, SetupProgram.ExeName);
            if (!File.Exists(stagedExe))
                throw new InvalidDataException("安装包缺少主程序：" + SetupProgram.ExeName);
            string uninstallerPath = Path.Combine(staging, SetupProgram.UninstallerName);
            ExtractFileResource("Uninstall.exe", uninstallerPath);

            if (progress != null) progress(76, "正在备份旧版本…");
            bool hadExisting = Directory.Exists(target)
                && Directory.GetFileSystemEntries(target).Length > 0;
            if (hadExisting)
            {
                if (!File.Exists(Path.Combine(
                        target, SetupProgram.ExeName)))
                {
                    throw new InvalidOperationException(
                        "目标目录非空且不是本软件安装目录，请选择空目录。");
                }
                Directory.Move(target, backup);
            }
            else if (Directory.Exists(target))
            {
                Directory.Delete(target, false);
            }

            Directory.Move(staging, target);
            staging = null;
            installedNew = true;

            if (progress != null) progress(82, "正在创建桌面快捷方式…");
            string exePath = Path.Combine(target, SetupProgram.ExeName);
            string iconLocation = exePath + ",0";
            string desktop = Environment.GetFolderPath(Environment.SpecialFolder.DesktopDirectory);
            CreateShortcut(Path.Combine(desktop, SetupProgram.ShortcutName + ".lnk"), exePath, target, iconLocation);

            if (progress != null) progress(88, "正在创建开始菜单项…");
            string programs = Environment.GetFolderPath(Environment.SpecialFolder.Programs);
            string startFolder = Path.Combine(programs, SetupProgram.ProgramFolderName);
            Directory.CreateDirectory(startFolder);
            CreateShortcut(Path.Combine(startFolder, SetupProgram.ShortcutName + ".lnk"), exePath, target, iconLocation);
            CreateShortcut(Path.Combine(startFolder, "卸载 " + SetupProgram.ShortcutName + ".lnk"), uninstallerPath, target, iconLocation);

            if (progress != null) progress(94, "正在注册卸载信息…");
            WriteUninstallRegistry(target, exePath, uninstallerPath);

            if (hadExisting && Directory.Exists(backup))
            {
                try { Directory.Delete(backup, true); }
                catch { }
            }
            backup = null;
            if (progress != null) progress(100, "安装完成！");
            return 0;
        }
        catch (Exception ex)
        {
            try
            {
                if (installedNew && Directory.Exists(target))
                    Directory.Delete(target, true);
                if (!String.IsNullOrEmpty(backup) && Directory.Exists(backup)
                    && !Directory.Exists(target))
                    Directory.Move(backup, target);
            }
            catch { }
            try
            {
                if (!String.IsNullOrEmpty(staging) && Directory.Exists(staging))
                    Directory.Delete(staging, true);
            }
            catch { }
            try
            {
                string desktop = Environment.GetFolderPath(
                    Environment.SpecialFolder.DesktopDirectory);
                string desktopLink = Path.Combine(
                    desktop, SetupProgram.ShortcutName + ".lnk");
                if (File.Exists(desktopLink)) File.Delete(desktopLink);
                string programs = Environment.GetFolderPath(
                    Environment.SpecialFolder.Programs);
                string startFolder = Path.Combine(
                    programs, SetupProgram.ProgramFolderName);
                if (Directory.Exists(startFolder))
                    Directory.Delete(startFolder, true);
                Registry.CurrentUser.DeleteSubKeyTree(
                    SetupProgram.RegKey, false);
            }
            catch { }
            try
            {
                string restoredExe = Path.Combine(
                    target, SetupProgram.ExeName);
                string restoredUninstaller = Path.Combine(
                    target, SetupProgram.UninstallerName);
                if (File.Exists(restoredExe)
                    && File.Exists(restoredUninstaller))
                {
                    string icon = restoredExe + ",0";
                    string desktop = Environment.GetFolderPath(
                        Environment.SpecialFolder.DesktopDirectory);
                    CreateShortcut(
                        Path.Combine(
                            desktop, SetupProgram.ShortcutName + ".lnk"),
                        restoredExe, target, icon);
                    WriteUninstallRegistry(
                        target, restoredExe, restoredUninstaller);
                    string programs = Environment.GetFolderPath(
                        Environment.SpecialFolder.Programs);
                    string startFolder = Path.Combine(
                        programs, SetupProgram.ProgramFolderName);
                    Directory.CreateDirectory(startFolder);
                    CreateShortcut(
                        Path.Combine(
                            startFolder, SetupProgram.ShortcutName + ".lnk"),
                        restoredExe, target, icon);
                    CreateShortcut(
                        Path.Combine(
                            startFolder,
                            "卸载 " + SetupProgram.ShortcutName + ".lnk"),
                        restoredUninstaller, target, icon);
                }
            }
            catch { }
            try
            {
                File.WriteAllText(Path.Combine(Path.GetTempPath(), "RS485ModbusSetup_error.log"),
                    DateTime.Now.ToString("yyyy-MM-dd HH:mm:ss") + "\r\nTarget: " + target + "\r\n\r\n" + ex);
            }
            catch { }
            return 1;
        }
    }

    public static int RunSilent(string target, bool launchAfter)
    {
        int code = Run(target, null);
        if (code == 0 && launchAfter)
        {
            try
            {
                Process.Start(new ProcessStartInfo
                {
                    FileName = Path.Combine(target, SetupProgram.ExeName),
                    WorkingDirectory = target,
                    UseShellExecute = true
                });
            }
            catch { }
        }
        return code;
    }

    private static void ExtractArchiveResource(string resourceName, string extractToDirectory)
    {
        using (Stream resource = Assembly.GetExecutingAssembly().GetManifestResourceStream(resourceName))
        {
            if (resource == null) throw new InvalidOperationException("安装包缺少内置资源：" + resourceName);
            string tempZip = Path.Combine(Path.GetTempPath(), "RS485ModbusPayload_" + Guid.NewGuid().ToString("N") + ".zip");
            using (var file = File.Create(tempZip)) resource.CopyTo(file);
            try
            {
                string root = Path.GetFullPath(extractToDirectory);
                if (!root.EndsWith(Path.DirectorySeparatorChar.ToString(), StringComparison.Ordinal)
                    && !root.EndsWith(Path.AltDirectorySeparatorChar.ToString(), StringComparison.Ordinal))
                {
                    root += Path.DirectorySeparatorChar;
                }
                using (ZipArchive archive = ZipFile.OpenRead(tempZip))
                {
                    foreach (ZipArchiveEntry entry in archive.Entries)
                    {
                        string destination = Path.GetFullPath(Path.Combine(root, entry.FullName));
                        if (!destination.StartsWith(root, StringComparison.OrdinalIgnoreCase))
                            throw new InvalidDataException("安装包包含非法路径：" + entry.FullName);
                        if (String.IsNullOrEmpty(entry.Name))
                        {
                            Directory.CreateDirectory(destination);
                            continue;
                        }
                        Directory.CreateDirectory(Path.GetDirectoryName(destination));
                        entry.ExtractToFile(destination, true);
                    }
                }
            }
            finally { try { File.Delete(tempZip); } catch { } }
        }
    }

    private static bool StopRunningApp(string target)
    {
        bool allStopped = true;
        string targetExe = Path.GetFullPath(
            Path.Combine(target, SetupProgram.ExeName));
        foreach (Process process in Process.GetProcessesByName(
                     Path.GetFileNameWithoutExtension(SetupProgram.ExeName)))
        {
            try
            {
                if (process.HasExited) continue;
                string processExe = Path.GetFullPath(process.MainModule.FileName);
                if (!String.Equals(processExe, targetExe,
                                   StringComparison.OrdinalIgnoreCase))
                    continue;
                process.CloseMainWindow();
                if (!process.WaitForExit(30000))
                    allStopped = false;
            }
            catch
            {
                allStopped = false;
            }
            finally
            {
                process.Dispose();
            }
        }
        return allStopped;
    }

    private static void ExtractFileResource(string resourceName, string destinationFile)
    {
        using (Stream resource = Assembly.GetExecutingAssembly().GetManifestResourceStream(resourceName))
        {
            if (resource == null) throw new InvalidOperationException("安装包缺少内置资源：" + resourceName);
            using (var file = File.Create(destinationFile)) resource.CopyTo(file);
        }
    }

    private static void CreateShortcut(string linkPath, string targetExe, string workingDir, string iconLocation)
    {
        Type shellType = Type.GetTypeFromProgID("WScript.Shell");
        object shell = Activator.CreateInstance(shellType);
        object shortcut = shellType.InvokeMember("CreateShortcut", BindingFlags.InvokeMethod, null, shell, new object[] { linkPath });
        Type sc = shortcut.GetType();
        sc.InvokeMember("TargetPath", BindingFlags.SetProperty, null, shortcut, new object[] { targetExe });
        sc.InvokeMember("WorkingDirectory", BindingFlags.SetProperty, null, shortcut, new object[] { workingDir });
        sc.InvokeMember("IconLocation", BindingFlags.SetProperty, null, shortcut, new object[] { iconLocation });
        sc.InvokeMember("Description", BindingFlags.SetProperty, null, shortcut, new object[] { "RS485 / Modbus RTU 监控软件" });
        sc.InvokeMember("Save", BindingFlags.InvokeMethod, null, shortcut, null);
    }

    private static void WriteUninstallRegistry(string target, string exePath, string uninstallerPath)
    {
        using (RegistryKey key = Registry.CurrentUser.CreateSubKey(SetupProgram.RegKey))
        {
            key.SetValue("DisplayName", SetupProgram.UninstallDisplayName);
            key.SetValue("DisplayVersion", "1.0.0");
            key.SetValue("Publisher", "ModbusProject");
            key.SetValue("InstallLocation", target);
            key.SetValue("DisplayIcon", exePath);
            key.SetValue("UninstallString", "\"" + uninstallerPath + "\"");
            key.SetValue("NoModify", 1, RegistryValueKind.DWord);
            key.SetValue("NoRepair", 1, RegistryValueKind.DWord);
            key.SetValue("EstimatedSize", EstimateSizeKb(target), RegistryValueKind.DWord);
        }
    }

    private static int EstimateSizeKb(string target)
    {
        try
        {
            long total = 0;
            foreach (string file in Directory.GetFiles(target, "*", SearchOption.AllDirectories))
                total += new FileInfo(file).Length;
            return (int)(total / 1024);
        }
        catch { return 0; }
    }
}

internal sealed class SetupForm : Form
{
    private static readonly Color Accent = Color.FromArgb(0x17, 0x6E, 0xA6);
    private static readonly Color AccentDark = Color.FromArgb(0x12, 0x5F, 0x90);
    private static readonly Color Muted = Color.FromArgb(0x5E, 0x70, 0x82);

    private readonly TextBox _pathBox;
    private readonly Button _installButton;
    private readonly Button _browseButton;
    private readonly ProgressBar _progress;
    private readonly Label _status;
    private volatile bool _finished;

    public string InstallPath { get; private set; }
    public bool LaunchAfter { get; private set; }

    private static Icon LoadAppIcon()
    {
        try
        {
            var stream = Assembly.GetExecutingAssembly().GetManifestResourceStream("SetupIcon.ico");
            if (stream != null) return new Icon(stream);
        }
        catch { }
        return null;
    }

    private static Image LoadLogo()
    {
        try
        {
            var stream = Assembly.GetExecutingAssembly().GetManifestResourceStream("SetupLogo.png");
            if (stream != null) return Image.FromStream(stream);
        }
        catch { }
        return null;
    }

    public SetupForm()
    {
        Text = SetupProgram.AppDisplayName + " 安装程序";
        var appIcon = LoadAppIcon();
        if (appIcon != null) Icon = appIcon;
        FormBorderStyle = FormBorderStyle.FixedDialog;
        MaximizeBox = false;
        MinimizeBox = false;
        StartPosition = FormStartPosition.CenterScreen;
        ClientSize = new Size(560, 384);
        BackColor = Color.White;
        Font = new Font("Microsoft YaHei UI", 9f);
        AutoScaleMode = AutoScaleMode.Dpi;

        var header = new Panel { Dock = DockStyle.Top, Height = 96, BackColor = Color.FromArgb(0xF3, 0xF7, 0xFB) };
        var iconBox = new PictureBox { Left = 22, Top = 22, Width = 52, Height = 52, SizeMode = PictureBoxSizeMode.Zoom };
        var logo = LoadLogo();
        if (logo != null) iconBox.Image = logo;
        var title = new Label { Text = SetupProgram.AppDisplayName,
            Font = new Font("Microsoft YaHei UI", 15f, FontStyle.Bold),
            ForeColor = Color.FromArgb(0x12, 0x3B, 0x5D), AutoSize = true, Left = 88, Top = 20 };
        var subtitle = new Label { Text = "RS485 / Modbus RTU 监控软件  ·  版本 1.0.0",
            Font = new Font("Microsoft YaHei UI", 9f), ForeColor = Muted, AutoSize = true, Left = 90, Top = 52 };
        header.Controls.Add(iconBox);
        header.Controls.Add(title);
        header.Controls.Add(subtitle);
        var line = new Panel { Dock = DockStyle.Top, Height = 1, BackColor = Color.FromArgb(0xDD, 0xE4, 0xEA) };

        var desc = new Label { Text = "安装程序会把软件安装到下面的文件夹，并创建桌面快捷方式与开始菜单项。安装过程不会修改或删除已有的用户配置与历史记录。",
            ForeColor = Color.FromArgb(0x33, 0x45, 0x56), Left = 24, Top = 118, Width = 512, Height = 42 };

        var pathLabel = new Label { Text = "安装位置：", Left = 24, Top = 172, AutoSize = true, ForeColor = Color.FromArgb(0x33, 0x45, 0x56) };
        _pathBox = new TextBox { Left = 24, Top = 194, Width = 424, Text = InstallerCore.DefaultInstallPath(), BorderStyle = BorderStyle.FixedSingle };
        _browseButton = new Button { Text = "浏览…", Left = 456, Top = 193, Width = 80, Height = 26 };
        _browseButton.Click += OnBrowse;

        _progress = new ProgressBar { Left = 24, Top = 244, Width = 512, Height = 18, Style = ProgressBarStyle.Continuous };
        _status = new Label { Text = "准备就绪，点击“开始安装”。", Left = 24, Top = 268, Width = 512, Height = 20, ForeColor = Muted };

        _installButton = new Button { Text = "开始安装", Left = 344, Top = 330, Width = 96, Height = 34,
            BackColor = Accent, ForeColor = Color.White, FlatStyle = FlatStyle.Flat,
            Font = new Font("Microsoft YaHei UI", 9f, FontStyle.Bold) };
        _installButton.FlatAppearance.BorderSize = 0;
        _installButton.Click += OnInstall;
        var cancelButton = new Button { Text = "取消", Left = 448, Top = 330, Width = 88, Height = 34, DialogResult = DialogResult.Cancel };
        cancelButton.Click += (s, e) => Close();
        CancelButton = cancelButton;

        Controls.Add(header);
        Controls.Add(line);
        Controls.Add(desc);
        Controls.Add(pathLabel);
        Controls.Add(_pathBox);
        Controls.Add(_browseButton);
        Controls.Add(_progress);
        Controls.Add(_status);
        Controls.Add(_installButton);
        Controls.Add(cancelButton);
    }

    private void OnBrowse(object sender, EventArgs e)
    {
        using (var dialog = new FolderBrowserDialog())
        {
            dialog.Description = "选择安装位置";
            dialog.SelectedPath = _pathBox.Text;
            if (dialog.ShowDialog(this) == DialogResult.OK) _pathBox.Text = dialog.SelectedPath;
        }
    }

    private void OnInstall(object sender, EventArgs e)
    {
        if (_finished) { Close(); return; }
        string target = _pathBox.Text.Trim();
        if (target.Length == 0)
        {
            MessageBox.Show(this, "请填写安装位置。", "提示", MessageBoxButtons.OK, MessageBoxIcon.Warning);
            return;
        }
        try { target = Path.GetFullPath(target); }
        catch
        {
            MessageBox.Show(this, "安装位置不是有效路径。", "提示", MessageBoxButtons.OK, MessageBoxIcon.Warning);
            return;
        }
        if (IsRootedDangerous(target))
        {
            MessageBox.Show(this, "请不要安装到磁盘根目录等系统位置。", "提示", MessageBoxButtons.OK, MessageBoxIcon.Warning);
            return;
        }
        string existing = Path.Combine(target, SetupProgram.ExeName);
        if (Directory.Exists(target) && File.Exists(existing))
        {
            var answer = MessageBox.Show(this, "该位置似乎已经安装了本软件。是否覆盖安装？", "已存在", MessageBoxButtons.YesNo, MessageBoxIcon.Question);
            if (answer != DialogResult.Yes) return;
        }
        InstallPath = target;
        _pathBox.Enabled = false;
        _browseButton.Enabled = false;
        _installButton.Enabled = false;
        _status.Text = "正在安装，请稍候…";
        _progress.Value = 0;

        var worker = new Thread(() =>
        {
            int code = InstallerCore.Run(target, (value, message) => SetProgress(value, message));
            if (code == 0)
            {
                LaunchAfter = true;
                BeginInvoke(new Action(FinishSucceeded));
            }
            else
            {
                string logPath = Path.Combine(Path.GetTempPath(), "RS485ModbusSetup_error.log");
                string detail = "";
                try { if (File.Exists(logPath)) detail = File.ReadAllText(logPath); } catch { }
                BeginInvoke(new Action(() =>
                {
                    _status.Text = "安装失败。";
                    _installButton.Text = "关闭";
                    _installButton.Enabled = true;
                    _finished = true;
                    MessageBox.Show(this, "安装失败。\r\n\r\n日志：" + logPath + "\r\n\r\n" + detail,
                        "安装失败", MessageBoxButtons.OK, MessageBoxIcon.Error);
                }));
            }
        });
        worker.IsBackground = true;
        worker.Start();
    }

    private static bool IsRootedDangerous(string target)
    {
        string root = Path.GetPathRoot(target) ?? "";
        string trimmed = target.TrimEnd('\\');
        return trimmed.Length <= root.TrimEnd('\\').Length;
    }

    private void SetProgress(int value, string message)
    {
        if (InvokeRequired) { BeginInvoke(new Action<int, string>(SetProgress), value, message); return; }
        _progress.Value = Math.Max(0, Math.Min(100, value));
        if (message != null) _status.Text = message;
    }

    private void FinishSucceeded()
    {
        _finished = true;
        _installButton.Text = "完成";
        _installButton.BackColor = AccentDark;
        _status.Text = "安装完成，已创建桌面快捷方式，软件即将启动。";
        MessageBox.Show(this, "安装完成！\r\n\r\n桌面已生成“" + SetupProgram.ShortcutName + "”快捷方式，双击即可运行。", "安装完成", MessageBoxButtons.OK, MessageBoxIcon.Information);
        Close();
    }
}
