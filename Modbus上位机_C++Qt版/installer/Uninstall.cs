using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Drawing;
using System.IO;
using System.Reflection;
using System.Text;
using System.Windows.Forms;
using Microsoft.Win32;

// RS485 / Modbus RTU 上位机 —— 卸载程序（纯托管）
internal static class UninstallProgram
{
    internal const string AppDisplayName = "RS485 / Modbus RTU 上位机";
    internal const string ShortcutName = "RS485 Modbus 上位机";
    internal const string ProgramFolderName = "RS485 Modbus Monitor";
    internal const string RegKey = @"Software\Microsoft\Windows\CurrentVersion\Uninstall\RS485ModbusMonitor";

    [STAThread]
    private static void Main()
    {
        Application.EnableVisualStyles();
        try
        {
            string self = Assembly.GetExecutingAssembly().Location;
            string installDir = Path.GetDirectoryName(self);

            var answer = MessageBox.Show(
                "确定要卸载“" + AppDisplayName + "”吗？\r\n\r\n软件程序会被移除，但您的配置和历史数据会保留（位于用户数据文件夹）。",
                "卸载 " + AppDisplayName,
                MessageBoxButtons.YesNo, MessageBoxIcon.Question);
            if (answer != DialogResult.Yes)
                return;

            // 先让主程序执行优雅退出，确保通信线程有机会关闭输出。
            if (!StopRunningApp(installDir))
                throw new InvalidOperationException(
                    "无法安全关闭正在运行的软件，请先手动关闭程序后再卸载。");

            // 收集删除失败项：删除动作仍然“尽力而为”，但结果必须如实报告，
            // 不能把失败吞掉后无条件提示“卸载完成”。
            var failures = new List<string>();

            // 1) 删除桌面快捷方式
            string desktopLnk = "";
            try
            {
                string desktop = Environment.GetFolderPath(Environment.SpecialFolder.DesktopDirectory);
                desktopLnk = Path.Combine(desktop, ShortcutName + ".lnk");
                if (File.Exists(desktopLnk)) File.Delete(desktopLnk);
            }
            catch (Exception ex) { failures.Add(FormatFailure(desktopLnk, ex)); }

            // 2) 删除开始菜单文件夹
            string startFolder = "";
            try
            {
                string programs = Environment.GetFolderPath(Environment.SpecialFolder.Programs);
                startFolder = Path.Combine(programs, ProgramFolderName);
                if (Directory.Exists(startFolder)) Directory.Delete(startFolder, true);
            }
            catch (Exception ex) { failures.Add(FormatFailure(startFolder, ex)); }

            // 3) 删除注册表卸载项
            try { Registry.CurrentUser.DeleteSubKeyTree(RegKey, false); }
            catch (Exception ex)
            {
                failures.Add(FormatFailure(@"HKEY_CURRENT_USER\" + RegKey, ex));
            }

            // 4) 删除安装目录里的所有文件与子目录（跳过正在运行的卸载器自身）
            DeleteDirectoryContents(installDir, self, failures);

            // 5) 按实际结果提示：全部成功才说“卸载完成”，否则列出失败项。
            if (failures.Count == 0)
            {
                MessageBox.Show(
                    "卸载完成。\r\n\r\n程序已移除，您的配置与历史数据已保留。",
                    "卸载完成", MessageBoxButtons.OK, MessageBoxIcon.Information);
            }
            else
            {
                const int MaxShown = 20;
                var message = new StringBuilder();
                message.AppendLine("部分文件未能删除，请重启后重试。");
                message.AppendLine();
                message.AppendLine("未能删除的项目（共 " + failures.Count + " 项）：");
                for (int i = 0; i < failures.Count && i < MaxShown; i++)
                    message.AppendLine("  · " + failures[i]);
                if (failures.Count > MaxShown)
                    message.AppendLine("  · ……另有 " + (failures.Count - MaxShown) + " 项未列出");
                message.AppendLine();
                message.AppendLine("重启后再运行一次卸载，或手动删除上述文件。");
                MessageBox.Show(message.ToString(), "卸载未完全完成",
                    MessageBoxButtons.OK, MessageBoxIcon.Warning);
            }

            // 6) 安排自删除：先让用户点“确定”，再启动后台 cmd 延迟删除自身与空目录
            ScheduleSelfDelete(self, installDir);
        }
        catch (Exception ex)
        {
            MessageBox.Show("卸载时遇到错误：\r\n\r\n" + ex.Message,
                "卸载", MessageBoxButtons.OK, MessageBoxIcon.Error);
        }
    }

    private static bool StopRunningApp(string installDir)
    {
        bool allStopped = true;
        try
        {
            foreach (var p in Process.GetProcessesByName("ModbusMonitor"))
            {
                try
                {
                    string dir = Path.GetDirectoryName(p.MainModule.FileName);
                    if (string.Equals(dir, installDir, StringComparison.OrdinalIgnoreCase))
                    {
                        p.CloseMainWindow();
                        if (!p.WaitForExit(30000))
                            allStopped = false;
                    }
                }
                catch { }
            }
        }
        catch { }
        return allStopped;
    }

    private static string FormatFailure(string target, Exception ex)
    {
        string item = string.IsNullOrEmpty(target) ? "（路径未知）" : target;
        return item + "（" + ex.Message + "）";
    }

    private static void DeleteDirectoryContents(string dir, string self, List<string> failures)
    {
        // 先删所有文件
        try
        {
            foreach (string file in Directory.GetFiles(dir))
            {
                try
                {
                    if (string.Equals(Path.GetFullPath(file), Path.GetFullPath(self), StringComparison.OrdinalIgnoreCase))
                        continue; // 卸载器自身正在运行，交由 ScheduleSelfDelete 延迟删除
                    File.SetAttributes(file, FileAttributes.Normal);
                    File.Delete(file);
                }
                catch (Exception ex)
                {
                    if (File.Exists(file)) failures.Add(FormatFailure(file, ex));
                }
            }
        }
        catch (Exception ex) { failures.Add(FormatFailure(dir, ex)); }

        // 再递归处理子目录
        try
        {
            foreach (string sub in Directory.GetDirectories(dir))
            {
                DeleteDirectoryContents(sub, self, failures);
                try
                {
                    Directory.Delete(sub, false);
                }
                catch (Exception ex)
                {
                    if (Directory.Exists(sub)) failures.Add(FormatFailure(sub, ex));
                }
            }
        }
        catch (Exception ex) { failures.Add(FormatFailure(dir, ex)); }
    }

    private static void ScheduleSelfDelete(string self, string installDir)
    {
        try
        {
            // Windows 无法删除正在运行的 EXE，必须等本进程退出后再删。
            // 做法：写一个临时 .bat，由独立 cmd 进程延迟执行：
            //   1) 反复尝试删除卸载器自身（进程退出后即可成功）
            //   2) 删除空目录（带重试，等待文件句柄释放）
            string batPath = Path.Combine(Path.GetTempPath(), "rs485_uninstall_" + Guid.NewGuid().ToString("N") + ".bat");
            string content = string.Join("\r\n", new string[]
            {
                "@echo off",
                "ping 127.0.0.1 -n 4 >nul",
                ":retry",
                "del /f /q \"" + self + "\" >nul 2>&1",
                "if exist \"" + self + "\" (ping 127.0.0.1 -n 2 >nul & goto retry)",
                "rmdir \"" + installDir + "\" /s /q >nul 2>&1",
                "del /f /q \"" + batPath + "\" >nul 2>&1"
            });
            File.WriteAllText(batPath, content, Encoding.Default);

            var psi = new ProcessStartInfo
            {
                FileName = Path.Combine(Environment.SystemDirectory, "cmd.exe"),
                Arguments = "/c \"" + batPath + "\"",
                WindowStyle = ProcessWindowStyle.Hidden,
                CreateNoWindow = true,
                UseShellExecute = true
            };
            Process.Start(psi);
        }
        catch (Exception ex)
        {
            try
            {
                File.AppendAllText(Path.Combine(Path.GetTempPath(), "RS485ModbusUninstall_error.log"),
                    DateTime.Now + " ScheduleSelfDelete: " + ex + "\r\n");
            }
            catch { }
        }
    }
}
