using System;
using System.ComponentModel;
using System.Diagnostics;
using System.IO;
using System.IO.Compression;
using System.Runtime.InteropServices;
using System.Security.Principal;
using System.Threading;
using System.Windows.Forms;
using Microsoft.Deployment.WindowsInstaller;

namespace BopCoreInstaller
{
    public class CustomActions
    {
        [DllImport("user32.dll", SetLastError = true)]
        static extern bool SetThreadDpiAwarenessContext(IntPtr dpiContext);

        [DllImport("user32.dll", SetLastError = true)]
        static extern bool SetProcessDPIAware();

        static readonly IntPtr DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2 = new IntPtr(-4);
        static readonly IntPtr DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE = new IntPtr(-3);

        [ComImport]
        [Guid("D57C7288-D4AD-4768-BE02-9D969532D960")]
        [InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
        interface IFileOpenDialog
        {
            [PreserveSig] int Show([In] IntPtr parent);
            void SetFileTypes(uint cFileTypes, IntPtr rgFilterSpec);
            void SetFileTypeIndex(uint iFileType);
            void GetFileTypeIndex(out uint piFileType);
            void Advise(IntPtr pfde, out uint pdwCookie);
            void Unadvise(uint dwCookie);
            void SetOptions([In] uint dwOptions);
            void GetOptions(out uint pdwOptions);
            void SetDefaultFolder([In, MarshalAs(UnmanagedType.Interface)] IShellItem psi);
            void SetFolder([In, MarshalAs(UnmanagedType.Interface)] IShellItem psi);
            void GetFolder([MarshalAs(UnmanagedType.Interface)] out IShellItem ppsi);
            void GetCurrentSelection([MarshalAs(UnmanagedType.Interface)] out IShellItem ppsi);
            void SetFileName([In, MarshalAs(UnmanagedType.LPWStr)] string pszName);
            void GetFileName([MarshalAs(UnmanagedType.LPWStr)] out string pszName);
            void SetTitle([In, MarshalAs(UnmanagedType.LPWStr)] string pszTitle);
            void SetOkButtonLabel([In, MarshalAs(UnmanagedType.LPWStr)] string pszText);
            void SetFileNameLabel([In, MarshalAs(UnmanagedType.LPWStr)] string pszLabel);
            void GetResult([MarshalAs(UnmanagedType.Interface)] out IShellItem ppsi);
            void AddPlace([In, MarshalAs(UnmanagedType.Interface)] IShellItem psi, uint fdap);
            void SetDefaultExtension([In, MarshalAs(UnmanagedType.LPWStr)] string pszDefaultExtension);
            void Close([MarshalAs(UnmanagedType.Error)] int hr);
            void SetClientGuid([In] ref Guid guid);
            void ClearClientData();
            void SetFilter([In, MarshalAs(UnmanagedType.Interface)] object pFilter);
        }

        [ComImport]
        [Guid("43826D1E-E718-42EE-BC55-A1E261C37BFE")]
        [InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
        interface IShellItem
        {
            void BindToHandler(IntPtr pbc, [In] ref Guid bhid, [In] ref Guid riid, out IntPtr ppv);
            void GetParent([MarshalAs(UnmanagedType.Interface)] out IShellItem ppsi);
            void GetDisplayName([In] uint sigdnName, [MarshalAs(UnmanagedType.LPWStr)] out string ppszName);
            void GetAttributes([In] uint sfgaoMask, out uint psfgaoAttribs);
            void Compare([In, MarshalAs(UnmanagedType.Interface)] IShellItem psi, [In] uint hint, out int piOrder);
        }

        [ComImport]
        [Guid("DC1C5A9C-E88A-4dde-A5A1-60F82A20AEF7")]
        class FileOpenDialogRC {}

        [DllImport("shell32.dll", CharSet = CharSet.Unicode, PreserveSig = false)]
        static extern void SHCreateItemFromParsingName(
            [In, MarshalAs(UnmanagedType.LPWStr)] string pszPath,
            IntPtr pbc,
            [In] ref Guid riid,
            [MarshalAs(UnmanagedType.Interface)] out IShellItem ppv);

        [CustomAction]
        public static ActionResult BrowseForFolder(Session session)
        {
            session.Log("BrowseForFolder Custom Action starting...");
            string selectedPath = null;

            var thread = new Thread(() =>
            {
                // Enable Per-Monitor V2 DPI awareness so dialog is crisp and not blurred by Windows scaling
                try
                {
                    if (!SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2))
                    {
                        SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE);
                    }
                }
                catch
                {
                    try { SetProcessDPIAware(); } catch { }
                }

                try
                {
                    var dialog = (IFileOpenDialog)new FileOpenDialogRC();
                    uint FOS_PICKFOLDERS = 0x20;
                    uint FOS_FORCEFILESYSTEM = 0x40;
                    dialog.SetOptions(FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM);
                    dialog.SetTitle("Select the folder to install BopCore");

                    string currentProp = session["WIXUI_INSTALLDIR"];
                    if (string.IsNullOrEmpty(currentProp)) currentProp = "INSTALLFOLDER";
                    string current = session[currentProp];

                    if (!string.IsNullOrEmpty(current) && Directory.Exists(current))
                    {
                        try
                        {
                            Guid guidShellItem = new Guid("43826D1E-E718-42EE-BC55-A1E261C37BFE");
                            IShellItem initialFolder;
                            SHCreateItemFromParsingName(current, IntPtr.Zero, ref guidShellItem, out initialFolder);
                            if (initialFolder != null)
                            {
                                dialog.SetFolder(initialFolder);
                            }
                        }
                        catch { }
                    }

                    int hr = dialog.Show(IntPtr.Zero);
                    if (hr == 0)
                    {
                        IShellItem item;
                        dialog.GetResult(out item);
                        string path;
                        item.GetDisplayName(0x80058000, out path); // SIGDN_FILESYSPATH
                        selectedPath = path;
                    }
                }
                catch (Exception ex)
                {
                    session.Log("IFileOpenDialog failed, falling back to FolderBrowserDialog: " + ex.Message);
                    using (var dialog = new FolderBrowserDialog())
                    {
                        dialog.Description = "Select the folder to install BopCore";
                        string currentProp = session["WIXUI_INSTALLDIR"];
                        if (string.IsNullOrEmpty(currentProp)) currentProp = "INSTALLFOLDER";
                        string current = session[currentProp];
                        if (!string.IsNullOrEmpty(current) && Directory.Exists(current))
                            dialog.SelectedPath = current;

                        if (dialog.ShowDialog() == DialogResult.OK)
                            selectedPath = dialog.SelectedPath;
                    }
                }
            });
            thread.SetApartmentState(ApartmentState.STA);
            thread.Start();
            thread.Join();

            if (!string.IsNullOrEmpty(selectedPath))
            {
                if (!selectedPath.EndsWith("\\")) selectedPath += "\\";

                string targetDirProp = session["WIXUI_INSTALLDIR"];
                if (string.IsNullOrEmpty(targetDirProp)) targetDirProp = "INSTALLFOLDER";

                session[targetDirProp] = selectedPath;
                session.Log("BrowseForFolder selected path: " + selectedPath);
            }
            return ActionResult.Success;
        }

        [CustomAction]
        public static ActionResult CleanupOnUninstall(Session session)
        {
            session.Log("BopCore: CleanupOnUninstall starting...");
            try
            {
                // 1. Delete Roaming AppData preferences (%APPDATA%\bopcello\BopCore)
                try
                {
                    string appData = Environment.GetFolderPath(Environment.SpecialFolder.ApplicationData);
                    string appDir = Path.Combine(appData, "bopcello", "BopCore");
                    if (Directory.Exists(appDir))
                    {
                        Directory.Delete(appDir, true);
                        session.Log("BopCore: Cleaned AppData: " + appDir);
                    }
                }
                catch (Exception ex)
                {
                    session.Log("BopCore: Failed to clean AppData: " + ex.Message);
                }

                // 2. Delete Local AppData (%LOCALAPPDATA%\bopcello\BopCore)
                try
                {
                    string localAppData = Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData);
                    string localDir = Path.Combine(localAppData, "bopcello", "BopCore");
                    if (Directory.Exists(localDir))
                    {
                        Directory.Delete(localDir, true);
                        session.Log("BopCore: Cleaned LocalAppData: " + localDir);
                    }
                }
                catch (Exception ex)
                {
                    session.Log("BopCore: Failed to clean LocalAppData: " + ex.Message);
                }
            }
            catch (Exception ex)
            {
                session.Log("BopCore: CleanupOnUninstall error: " + ex.Message);
            }

            return ActionResult.Success;
        }

        [CustomAction]
        public static ActionResult EnsureElevated(Session session)
        {
            try
            {
                bool isAdmin;
                using (var identity = WindowsIdentity.GetCurrent())
                {
                    var principal = new WindowsPrincipal(identity);
                    isAdmin = principal.IsInRole(WindowsBuiltInRole.Administrator);
                }

                if (isAdmin)
                {
                    return ActionResult.Success;
                }

                string msiPath = session["OriginalDatabase"];
                if (string.IsNullOrEmpty(msiPath) || !File.Exists(msiPath))
                {
                    session.Log("EnsureElevated: OriginalDatabase not found, continuing unelevated.");
                    return ActionResult.Success;
                }

                session.Log("EnsureElevated: Relaunching msiexec with administrator privileges...");
                var startInfo = new ProcessStartInfo
                {
                    FileName = "msiexec.exe",
                    Arguments = "/i \"" + msiPath + "\"",
                    Verb = "runas",
                    UseShellExecute = true
                };

                Process.Start(startInfo);
                return ActionResult.UserExit;
            }
            catch (Win32Exception ex)
            {
                session.Log("EnsureElevated: Elevation cancelled or failed (" + ex.NativeErrorCode + "): " + ex.Message);
                return ActionResult.UserExit;
            }
            catch (Exception ex)
            {
                session.Log("EnsureElevated: Unexpected error: " + ex.Message);
                return ActionResult.Success;
            }
        }

        [CustomAction]
        public static ActionResult ExtractToolchains(Session session)
        {
            try
            {
                string installDir = session.CustomActionData["INSTALLFOLDER"];
                if (string.IsNullOrEmpty(installDir))
                {
                    session.Log("ExtractToolchains: INSTALLFOLDER not provided.");
                    return ActionResult.Success;
                }

                // Preferred path: solid LZMA2 payload.7z extracted via bundled standalone 7zr.exe
                string payload7z = Path.Combine(installDir, "payload.7z");
                string sevenZr = Path.Combine(installDir, "7zr.exe");
                if (File.Exists(payload7z))
                {
                    if (!File.Exists(sevenZr))
                    {
                        session.Log("ExtractToolchains ERROR: payload.7z present but 7zr.exe missing at " + sevenZr);
                        return ActionResult.Failure;
                    }

                    string tcDir = Path.Combine(installDir, "Toolchains");
                    if (Directory.Exists(tcDir))
                    {
                        Directory.Delete(tcDir, true);
                    }
                    string dbDir = Path.Combine(installDir, "component_database");
                    if (Directory.Exists(dbDir))
                    {
                        Directory.Delete(dbDir, true);
                    }

                    string cleanInstallDir = installDir.TrimEnd('\\');
                    var psi = new ProcessStartInfo
                    {
                        FileName = sevenZr,
                        Arguments = "x \"" + payload7z + "\" -o\"" + cleanInstallDir + "\" -y",
                        WorkingDirectory = cleanInstallDir,
                        UseShellExecute = false,
                        CreateNoWindow = true,
                        RedirectStandardOutput = true,
                        RedirectStandardError = true
                    };
                    session.Log("ExtractToolchains: Extracting " + payload7z + " into " + cleanInstallDir);
                    using (var proc = Process.Start(psi))
                    {
                        string stdout = proc.StandardOutput.ReadToEnd();
                        string stderr = proc.StandardError.ReadToEnd();
                        proc.WaitForExit();
                        if (proc.ExitCode != 0)
                        {
                            session.Log("ExtractToolchains 7zr failed (exit " + proc.ExitCode + "): " + stderr + "\n" + stdout);
                            return ActionResult.Failure;
                        }
                    }

                    try { File.Delete(payload7z); } catch { }
                    try { File.Delete(sevenZr); } catch { }
                    session.Log("ExtractToolchains: payload.7z extracted and cleaned up successfully.");
                    return ActionResult.Success;
                }

                // Fallback path: legacy toolchains.zip
                string zipPath = Path.Combine(installDir, "toolchains.zip");
                if (!File.Exists(zipPath))
                {
                    session.Log("ExtractToolchains: neither payload.7z nor toolchains.zip found in " + installDir);
                    return ActionResult.Success;
                }

                string targetDir = Path.Combine(installDir, "Toolchains");
                if (Directory.Exists(targetDir))
                {
                    Directory.Delete(targetDir, true);
                }

                session.Log("ExtractToolchains: Extracting " + zipPath + " to " + targetDir);
                ZipFile.ExtractToDirectory(zipPath, targetDir);
                File.Delete(zipPath);
                session.Log("ExtractToolchains: Completed.");
            }
            catch (Exception ex)
            {
                session.Log("ExtractToolchains error: " + ex.Message);
                return ActionResult.Failure;
            }

            return ActionResult.Success;
        }

        [CustomAction]
        public static ActionResult RemoveToolchains(Session session)
        {
            try
            {
                string installDir = session.CustomActionData["INSTALLFOLDER"];
                if (string.IsNullOrEmpty(installDir))
                {
                    return ActionResult.Success;
                }

                foreach (string sub in new[] { "Toolchains", "component_database" })
                {
                    string targetDir = Path.Combine(installDir, sub);
                    if (Directory.Exists(targetDir))
                    {
                        session.Log("RemoveToolchains: Deleting " + targetDir);
                        Directory.Delete(targetDir, true);
                    }
                }
            }
            catch (Exception ex)
            {
                session.Log("RemoveToolchains error: " + ex.Message);
            }

            return ActionResult.Success;
        }
    }
}

