using System;
using System.Collections.Generic;
using System.IO;
using System.Runtime.InteropServices;
using System.Text.RegularExpressions;
using System.Threading;
using Microsoft.Win32.SafeHandles;

namespace RB2Launcher;

/// <summary>Reads controllers from Linux evdev and reports them in XInput terms. Not in the original source.</summary>
// ponytail: assumes 64-bit input_event records and drivers that follow the kernel gamepad layout; use SDL if odd pads turn up.
public sealed class LinuxPads
{
	private const int EventSize = 24;

	private readonly Dictionary<string, Pad> pads = new Dictionary<string, Pad>();

	public bool Connected { get { lock (pads) { return pads.Count > 0; } } }

	/// <summary>Opens controllers that appeared since the last call.</summary>
	public void Scan()
	{
		if (!OperatingSystem.IsLinux())
		{
			return;
		}
		try
		{
			foreach ((string path, bool sony) in Find(File.ReadAllText("/proc/bus/input/devices")))
			{
				lock (pads)
				{
					if (pads.ContainsKey(path))
					{
						continue;
					}
				}
				Open(path, sony);
			}
		}
		catch (Exception ex) when (ex is IOException or UnauthorizedAccessException)
		{
		}
	}

	public List<PadState> Read()
	{
		lock (pads)
		{
			List<PadState> states = new List<PadState>();
			foreach (Pad pad in pads.Values)
			{
				lock (pad)
				{
					states.Add(pad.State);
				}
			}
			return states;
		}
	}

	/// <summary>Controllers are the devices the kernel also gives a joystick node.</summary>
	public static List<(string Path, bool Sony)> Find(string devices)
	{
		List<(string, bool)> found = new List<(string, bool)>();
		foreach (string block in devices.Split("\n\n"))
		{
			Match handlers = Regex.Match(block, @"^H: Handlers=(.*)$", RegexOptions.Multiline);
			Match node = Regex.Match(handlers.Value, @"\bevent\d+\b");
			// Motion sensors and touchpads of the same controller have no A button (key 0x130).
			if (node.Success && Regex.IsMatch(handlers.Value, @"\bjs\d+\b") && HasKey(block, 0x130))
			{
				found.Add(("/dev/input/" + node.Value, block.Contains("Vendor=054c", StringComparison.OrdinalIgnoreCase)));
			}
		}
		return found;
	}

	private static bool HasKey(string block, int key)
	{
		Match keys = Regex.Match(block, @"^B: KEY=(.*)$", RegexOptions.Multiline);
		string[] words = keys.Groups[1].Value.Trim().Split(' ');
		int word = words.Length - 1 - key / 64;
		return word >= 0 && ulong.TryParse(words[word], System.Globalization.NumberStyles.HexNumber, null, out ulong bits) && (bits >> (key % 64) & 1) != 0;
	}

	private void Open(string path, bool sony)
	{
		FileStream stream;
		try
		{
			stream = new FileStream(path, FileMode.Open, FileAccess.Read, FileShare.ReadWrite, 0);
		}
		catch (Exception ex) when (ex is IOException or UnauthorizedAccessException)
		{
			return;
		}
		Pad pad = new Pad(sony);
		foreach (ushort axis in Pad.Axes)
		{
			if (Ioctl(stream.SafeFileHandle, 0x80184540u + axis, out AbsInfo info) >= 0)
			{
				pad.SetRange(axis, info.Minimum, info.Maximum);
				pad.Handle(3, axis, info.Value);
			}
		}
		lock (pads)
		{
			pads[path] = pad;
		}
		new Thread(() =>
		{
			byte[] record = new byte[EventSize];
			try
			{
				while (true)
				{
					stream.ReadExactly(record);
					lock (pad)
					{
						pad.Handle(BitConverter.ToUInt16(record, 16), BitConverter.ToUInt16(record, 18), BitConverter.ToInt32(record, 20));
					}
				}
			}
			catch (Exception ex) when (ex is IOException or UnauthorizedAccessException)
			{
			}
			lock (pads)
			{
				pads.Remove(path);
			}
			stream.Dispose();
		}) { IsBackground = true, Name = "Controller " + path }.Start();
	}

	private struct AbsInfo
	{
		public int Value, Minimum, Maximum, Fuzz, Flat, Resolution;
	}

	[DllImport("libc", EntryPoint = "ioctl", SetLastError = true)]
	private static extern int Ioctl(SafeFileHandle file, nuint request, out AbsInfo info);

	public sealed class Pad(bool sony)
	{
		public static readonly ushort[] Axes = [0, 1, 2, 3, 4, 5, 16, 17];

		private readonly Dictionary<ushort, (int Min, int Max)> ranges = new Dictionary<ushort, (int, int)>();

		private PadState state;

		public PadState State => state;

		public void SetRange(ushort axis, int min, int max)
		{
			ranges[axis] = (min, max);
		}

		public void Handle(ushort type, ushort code, int value)
		{
			if (type == 1)
			{
				// The Xbox driver reports X as 0x133 and Y as 0x134; the PlayStation driver has them the other way round.
				int bit = code switch
				{
					0x130 => 0x1000,
					0x131 => 0x2000,
					0x133 => sony ? 0x8000 : 0x4000,
					0x134 => sony ? 0x4000 : 0x8000,
					0x136 => 0x100,
					0x137 => 0x200,
					0x13a => 0x20,
					0x13b => 0x10,
					0x13d => 0x40,
					0x13e => 0x80,
					0x220 => 1,
					0x221 => 2,
					0x222 => 4,
					0x223 => 8,
					_ => 0
				};
				Set(bit, value != 0);
			}
			else if (type == 3)
			{
				switch (code)
				{
					case 0: state.ThumbLX = Stick(code, value); break;
					case 1: state.ThumbLY = Flip(Stick(code, value)); break;
					case 2: state.LeftTrigger = (byte)(Share(code, value) * 255); break;
					case 3: state.ThumbRX = Stick(code, value); break;
					case 4: state.ThumbRY = Flip(Stick(code, value)); break;
					case 5: state.RightTrigger = (byte)(Share(code, value) * 255); break;
					case 16: Set(4, value < 0); Set(8, value > 0); break;
					case 17: Set(1, value < 0); Set(2, value > 0); break;
				}
			}
		}

		private void Set(int bit, bool on)
		{
			state.Buttons = (ushort)(on ? state.Buttons | bit : state.Buttons & ~bit);
		}

		private double Share(ushort axis, int value)
		{
			(int min, int max) = ranges.GetValueOrDefault(axis, (0, 255));
			return max > min ? Math.Clamp(((double)value - min) / ((double)max - min), 0, 1) : 0;
		}

		private short Stick(ushort axis, int value)
		{
			return (short)Math.Round(Share(axis, value) * 65535 - 32768);
		}

		private static short Flip(short value)
		{
			return (short)(-1 - value);
		}
	}
}
