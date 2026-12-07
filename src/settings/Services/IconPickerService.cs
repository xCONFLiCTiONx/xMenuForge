using System.IO;
using System.Runtime.InteropServices;
using System.Text;
using System.Windows;
using System.Windows.Interop;
using System.Windows.Media;
using System.Windows.Media.Imaging;

namespace xMenuForge.Settings.Services;

public static class IconPickerService
{
    public static string DefaultIconLibrary =>
        Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.System), "imageres.dll");

    [DllImport("shell32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
    private static extern int PickIconDlg(IntPtr hwndOwner, StringBuilder lpstrFile, int nMaxFile, ref int lpdwIconIndex);

    [DllImport("shell32.dll", CharSet = CharSet.Unicode)]
    private static extern uint ExtractIconExW(string lpszFile, int nIconIndex, out IntPtr phiconLarge, out IntPtr phiconSmall, uint nIcons);

    [DllImport("user32.dll", CharSet = CharSet.Unicode)]
    private static extern IntPtr LoadImageW(IntPtr hInst, string name, uint type, int cx, int cy, uint fuLoad);

    [DllImport("user32.dll", SetLastError = true)]
    [return: MarshalAs(UnmanagedType.Bool)]
    private static extern bool DestroyIcon(IntPtr hIcon);

    private const uint IMAGE_ICON = 1;
    private const uint LR_LOADFROMFILE = 0x0010;

    /// <summary>
    /// Opens the native Windows "Change Icon" dialog (PickIconDlg), defaulting to imageres.dll.
    /// Returns the chosen icon spec ("path,index" or "path.ico"), or null if cancelled.
    /// </summary>
    public static string? PickIcon(Window? owner, string? currentIconSpec)
    {
        var (file, index) = ParseIconSpec(currentIconSpec);

        // Default to imageres.dll unless current spec points to an existing .dll or .exe
        string initialFile = DefaultIconLibrary;
        int initialIndex = 0;

        if (!string.IsNullOrWhiteSpace(file))
        {
            string expanded = Environment.ExpandEnvironmentVariables(file);
            string ext = Path.GetExtension(expanded).ToLowerInvariant();
            if ((ext == ".dll" || ext == ".exe") && File.Exists(expanded))
            {
                initialFile = expanded;
                initialIndex = index;
            }
        }

        var sb = new StringBuilder(initialFile, 1024);
        IntPtr hwnd = owner != null ? new WindowInteropHelper(owner).Handle : IntPtr.Zero;
        int pickedIndex = initialIndex;

        int res = PickIconDlg(hwnd, sb, sb.Capacity, ref pickedIndex);
        if (res == 0) return null;

        string chosenPath = Environment.ExpandEnvironmentVariables(sb.ToString().Trim());
        if (string.IsNullOrWhiteSpace(chosenPath)) return null;

        if (chosenPath.EndsWith(".ico", StringComparison.OrdinalIgnoreCase) && pickedIndex == 0)
        {
            return chosenPath;
        }
        return $"{chosenPath},{pickedIndex}";
    }

    public static (string FilePath, int Index) ParseIconSpec(string? iconSpec)
    {
        if (string.IsNullOrWhiteSpace(iconSpec)) return ("", 0);
        string s = iconSpec.Trim();
        int comma = s.LastIndexOf(',');
        if (comma > 0 && int.TryParse(s[(comma + 1)..].Trim(), out int idx))
        {
            return (s[..comma].Trim().Trim('"'), idx);
        }
        return (s.Trim('"'), 0);
    }

    public static ImageSource? LoadIconPreview(string? iconSpec, string iconTheme = "auto")
    {
        if (string.IsNullOrWhiteSpace(iconSpec)) return null;

        try
        {
            var (file, index) = ParseIconSpec(iconSpec);
            string resolved = ResolveIconFilePath(file, iconTheme);
            if (string.IsNullOrWhiteSpace(resolved) || !File.Exists(resolved)) return null;

            IntPtr hIcon = IntPtr.Zero;
            if (resolved.EndsWith(".ico", StringComparison.OrdinalIgnoreCase))
            {
                hIcon = LoadImageW(IntPtr.Zero, resolved, IMAGE_ICON, 32, 32, LR_LOADFROMFILE);
            }
            else
            {
                ExtractIconExW(resolved, index, out IntPtr hLarge, out IntPtr hSmall, 1);
                if (hLarge != IntPtr.Zero)
                {
                    hIcon = hLarge;
                    if (hSmall != IntPtr.Zero) DestroyIcon(hSmall);
                }
                else if (hSmall != IntPtr.Zero)
                {
                    hIcon = hSmall;
                }
            }

            if (hIcon == IntPtr.Zero) return null;
            try
            {
                var src = Imaging.CreateBitmapSourceFromHIcon(
                    hIcon,
                    Int32Rect.Empty,
                    BitmapSizeOptions.FromEmptyOptions());
                src.Freeze();
                return src;
            }
            finally
            {
                DestroyIcon(hIcon);
            }
        }
        catch
        {
            return null;
        }
    }

    private static string ResolveIconFilePath(string file, string iconTheme)
    {
        string expanded = Environment.ExpandEnvironmentVariables(file);
        if (Path.IsPathRooted(expanded)) return expanded;

        string baseDir = AppContext.BaseDirectory;
        string themeFolder = string.Equals(iconTheme, "light", StringComparison.OrdinalIgnoreCase) ? "Light" : "Dark";

        string rel = expanded;
        string themedRel;
        if (rel.StartsWith(@"Icons\", StringComparison.OrdinalIgnoreCase))
            themedRel = Path.Combine("Icons", themeFolder, rel[6..]);
        else if (rel.StartsWith(@"Assets\", StringComparison.OrdinalIgnoreCase))
            themedRel = Path.Combine("Icons", themeFolder, rel[7..]);
        else
            themedRel = Path.Combine("Icons", themeFolder, rel);

        string p1 = Path.Combine(baseDir, themedRel);
        if (File.Exists(p1)) return p1;

        string p2 = Path.Combine(baseDir, rel);
        if (File.Exists(p2)) return p2;

        return expanded;
    }
}
