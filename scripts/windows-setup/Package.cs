using System;
using System.Diagnostics;
using System.IO;
using Microsoft.Win32;

internal static class Package {
    internal const string FileName="product.exe";
    const string Key=@"Software\Microsoft\Windows\CurrentVersion\Uninstall\"+Build.Name;

    internal static int Run(string path){
        // Don't silently downgrade a later locally installed version.
        using(var previous=Registry.CurrentUser.OpenSubKey(Key)){
            Version installed;
            if(previous!=null && Version.TryParse(previous.GetValue("DisplayVersion") as string,out installed)
                && installed>new Version(Build.Version))return 1638;
        }
        var info=new ProcessStartInfo {
            FileName=path,
            WorkingDirectory=Path.GetDirectoryName(path),
            Arguments="/S",
            UseShellExecute=false
        };
        using(var process=Process.Start(info)){
            process.WaitForExit();
            if(process.ExitCode!=0)return process.ExitCode;
        }
        // A successful NSIS exit by itself does not prove the expected version is present.
        using(var entry=Registry.CurrentUser.OpenSubKey(Key)){
            if(entry==null || (string)entry.GetValue("DisplayVersion")!=Build.Version)return -2;
            string location=entry.GetValue("InstallLocation") as string;
            if(String.IsNullOrEmpty(location))return -2;
            string folder=location.Trim('"');
            if(!Path.IsPathRooted(folder) || folder.StartsWith(@"\\") ||
               !File.Exists(Path.Combine(folder,Product.ProcessName+".exe")))return -2;
        }
        return 0;
    }
}
