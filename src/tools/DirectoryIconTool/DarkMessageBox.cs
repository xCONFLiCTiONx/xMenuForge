using System;
using System.Drawing;
using System.Runtime.InteropServices;
using System.Windows.Forms;

namespace DirectoryIconTool
{
    public sealed class DarkMessageBox : Form
    {
        [DllImport("dwmapi.dll", PreserveSig = true)]
        private static extern int DwmSetWindowAttribute(IntPtr hwnd, int attr, ref int attrValue, int attrSize);

        private DarkMessageBox(string message, string title, MessageBoxButtons buttons, MessageBoxIcon icon)
        {
            Text = string.IsNullOrWhiteSpace(title) ? "Directory Icon Tool" : title;
            FormBorderStyle = FormBorderStyle.FixedDialog;
            MaximizeBox = false;
            MinimizeBox = false;
            ShowInTaskbar = false;
            StartPosition = FormStartPosition.CenterParent;
            BackColor = Color.FromArgb(18, 18, 20);
            ForeColor = Color.FromArgb(244, 244, 245);
            Font = new Font("Segoe UI", 9.5f);
            ClientSize = new Size(440, 170);

            HandleCreated += (_, _) =>
            {
                try
                {
                    int dark = 1;
                    DwmSetWindowAttribute(Handle, 20, ref dark, sizeof(int));
                    int border = 0x00332C2C;
                    DwmSetWindowAttribute(Handle, 34, ref border, sizeof(int));
                    int caption = 0x00181515;
                    DwmSetWindowAttribute(Handle, 35, ref caption, sizeof(int));
                    int text = 0x00F5F4F4;
                    DwmSetWindowAttribute(Handle, 36, ref text, sizeof(int));
                }
                catch { }
            };

            var bodyPanel = new Panel
            {
                Dock = DockStyle.Fill,
                Padding = new Padding(20, 18, 20, 14),
                BackColor = Color.FromArgb(18, 18, 20)
            };

            var lbl = new Label
            {
                Text = message ?? string.Empty,
                ForeColor = Color.FromArgb(244, 244, 245),
                BackColor = Color.Transparent,
                AutoSize = false,
                Dock = DockStyle.Fill,
                TextAlign = ContentAlignment.MiddleLeft
            };
            bodyPanel.Controls.Add(lbl);

            var footer = new Panel
            {
                Dock = DockStyle.Bottom,
                Height = 52,
                BackColor = Color.FromArgb(21, 21, 24),
                Padding = new Padding(14, 10, 14, 10)
            };

            var flow = new FlowLayoutPanel
            {
                Dock = DockStyle.Fill,
                FlowDirection = FlowDirection.RightToLeft,
                BackColor = Color.Transparent
            };

            void AddButton(string text, DialogResult result, bool primary, bool isAccept, bool isCancel)
            {
                var btn = new Button
                {
                    Text = text,
                    DialogResult = result,
                    Width = 88,
                    Height = 30,
                    FlatStyle = FlatStyle.Flat,
                    Cursor = Cursors.Hand,
                    Margin = new Padding(8, 0, 0, 0),
                    Font = new Font("Segoe UI", 9f, FontStyle.Bold),
                    BackColor = primary ? Color.FromArgb(243, 128, 32) : Color.FromArgb(34, 34, 39),
                    ForeColor = primary ? Color.FromArgb(18, 18, 20) : Color.FromArgb(244, 244, 245)
                };
                btn.FlatAppearance.BorderColor = primary ? Color.FromArgb(243, 128, 32) : Color.FromArgb(44, 44, 51);
                btn.FlatAppearance.BorderSize = 1;
                flow.Controls.Add(btn);
                if (isAccept) AcceptButton = btn;
                if (isCancel) CancelButton = btn;
            }

            switch (buttons)
            {
                case MessageBoxButtons.YesNo:
                    AddButton("Yes", DialogResult.Yes, true, true, false);
                    AddButton("No", DialogResult.No, false, false, true);
                    break;
                case MessageBoxButtons.OKCancel:
                    AddButton("OK", DialogResult.OK, true, true, false);
                    AddButton("Cancel", DialogResult.Cancel, false, false, true);
                    break;
                default:
                    AddButton("OK", DialogResult.OK, true, true, true);
                    break;
            }

            footer.Controls.Add(flow);
            Controls.Add(bodyPanel);
            Controls.Add(footer);
        }

        public static DialogResult Show(string message, string title = "Directory Icon Tool", MessageBoxButtons buttons = MessageBoxButtons.OK, MessageBoxIcon icon = MessageBoxIcon.None)
        {
            using var dlg = new DarkMessageBox(message, title, buttons, icon);
            var active = Form.ActiveForm;
            if (active != null && active.Visible)
                return dlg.ShowDialog(active);
            dlg.StartPosition = FormStartPosition.CenterScreen;
            return dlg.ShowDialog();
        }
    }
}
