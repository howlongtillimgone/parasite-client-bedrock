using System;
using System.Runtime.InteropServices;
using System.Text;
using System.Windows.Controls;
using Parasite.Launcher.Core;

namespace Parasite.Launcher.UI
{
    /// <summary>A top-bar page. <see cref="Refresh"/> runs on the UI thread a few times a second with the latest state.</summary>
    public abstract class Page : Grid
    {
        public abstract string Key { get; }
        public virtual double BackdropStrength => 0.45;
        public abstract void Refresh(ClientState s, GameState g);
    }

    public static class Keys
    {
        [DllImport("user32")] static extern uint MapVirtualKey(uint code, uint mapType);
        [DllImport("user32", CharSet = CharSet.Unicode)] static extern int GetKeyNameText(int lParam, StringBuilder name, int size);

        public static string Name(int vk)
        {
            switch (vk)
            {
                case 0: return "Bind";
                case 0x01: return "Mouse 1";
                case 0x02: return "Mouse 2";
                case 0x04: return "Mouse 3";
                case 0x05: return "Mouse 4";
                case 0x06: return "Mouse 5";
                case 0xA0: return "Left Shift";
                case 0xA1: return "Right Shift";
                case 0xA2: return "Left Ctrl";
                case 0xA3: return "Right Ctrl";
                case 0xA4: return "Left Alt";
                case 0xA5: return "Right Alt";
            }
            uint sc = MapVirtualKey((uint)vk, 0);
            if (vk >= 0x21 && vk <= 0x2E) sc |= 0x100;   // page up/down, end, home, arrows, insert, delete
            var sb = new StringBuilder(64);
            return GetKeyNameText((int)(sc << 16), sb, 64) > 0 ? sb.ToString() : "Key " + vk;
        }
    }
}
