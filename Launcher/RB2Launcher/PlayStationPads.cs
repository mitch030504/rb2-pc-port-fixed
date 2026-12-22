using System;
using System.Collections.Generic;
using System.Runtime.InteropServices;
using System.Threading;
using Microsoft.Win32.SafeHandles;

namespace RB2Launcher;

public sealed class PlayStationPads : IDisposable
{
	private sealed class Pad
	{
		public required string Path;

		public required SafeFileHandle Handle;

		public required ushort Product;

		public required int ReportLength;

		public volatile bool Alive = true;

		public PadState State;

		public readonly object Lock = new object();
	}

	private struct HiddAttributes
	{
		public int Size;

		public ushort VendorID;

		public ushort ProductID;

		public ushort VersionNumber;
	}

	private struct HidpCaps
	{
		public ushort Usage;

		public ushort UsagePage;

		public ushort InputReportByteLength;

		public ushort OutputReportByteLength;

		public ushort FeatureReportByteLength;

		[MarshalAs(UnmanagedType.ByValArray, SizeConst = 17)]
		public ushort[] Reserved;

		public ushort NumberLinkCollectionNodes;

		public ushort NumberInputButtonCaps;

		public ushort NumberInputValueCaps;

		public ushort NumberInputDataIndices;

		public ushort NumberOutputButtonCaps;

		public ushort NumberOutputValueCaps;

		public ushort NumberOutputDataIndices;

		public ushort NumberFeatureButtonCaps;

		public ushort NumberFeatureValueCaps;

		public ushort NumberFeatureDataIndices;
	}

	private struct SpDeviceInterfaceData
	{
		public int Size;

		public Guid InterfaceClassGuid;

		public uint Flags;

		public nint Reserved;
	}

	private const ushort SonyVendor = 1356;

	private static readonly ushort[] DualSenseProducts = new ushort[2] { 3302, 3570 };

	private static readonly ushort[] DualShock4Products = new ushort[3] { 1476, 2508, 2976 };

	private readonly List<Pad> pads = new List<Pad>();

	private readonly object padsLock = new object();

	private DateTime nextScan = DateTime.MinValue;

	private bool available = true;

	private readonly HashSet<string> notPads = new HashSet<string>(StringComparer.OrdinalIgnoreCase);

	private const uint GenericRead = 2147483648u;

	private const uint FileShareRead = 1u;

	private const uint FileShareWrite = 2u;

	private const uint OpenExisting = 3u;

	private const uint DigcfPresent = 2u;

	private const uint DigcfDeviceInterface = 16u;

	private const int HidpStatusSuccess = 1114112;

	public bool Connected
	{
		get
		{
			lock (padsLock)
			{
				return pads.Exists((Pad p) => p.Alive);
			}
		}
	}

	public PadState Read()
	{
		if (DateTime.UtcNow >= nextScan)
		{
			Scan();
		}
		PadState result = default;
		lock (padsLock)
		{
			pads.RemoveAll((Pad p) =>
			{
				if (p.Alive)
				{
					return false;
				}
				p.Handle.Dispose();
				return true;
			});
			foreach (Pad pad in pads)
			{
				PadState state;
				lock (pad.Lock)
				{
					state = pad.State;
				}
				result.Buttons |= state.Buttons;
				result.LeftTrigger = Math.Max(result.LeftTrigger, state.LeftTrigger);
				result.RightTrigger = Math.Max(result.RightTrigger, state.RightTrigger);
				if (Math.Abs((int)state.ThumbLX) + Math.Abs((int)state.ThumbLY) > Math.Abs((int)result.ThumbLX) + Math.Abs((int)result.ThumbLY))
				{
					result.ThumbLX = state.ThumbLX;
					result.ThumbLY = state.ThumbLY;
				}
				if (Math.Abs((int)state.ThumbRX) + Math.Abs((int)state.ThumbRY) > Math.Abs((int)result.ThumbRX) + Math.Abs((int)result.ThumbRY))
				{
					result.ThumbRX = state.ThumbRX;
					result.ThumbRY = state.ThumbRY;
				}
			}
			return result;
		}
	}

	public static bool TryParse(ushort product, int reportLength, ReadOnlySpan<byte> r, out PadState state)
	{
		state = default;
		if (r.Length < 1)
		{
			return false;
		}
		bool flag = Array.IndexOf(DualSenseProducts, product) >= 0;
		byte b = r[0];
		int num;
		int num2;
		int num3;
		if (b != 1)
		{
			if (b != 17)
			{
				if (b != 49 || !flag)
				{
					goto IL_0073;
				}
				num = 2;
				num2 = 6;
				num3 = 9;
			}
			else
			{
				if (flag)
				{
					goto IL_0073;
				}
				num = 3;
				num3 = 7;
				num2 = 10;
			}
		}
		else if (flag && reportLength == 64)
		{
			num = 1;
			num2 = 5;
			num3 = 8;
		}
		else
		{
			num = 1;
			num3 = 5;
			num2 = 8;
		}
		if (r.Length < Math.Max(num + 4, Math.Max(num3 + 3, num2 + 2)))
		{
			return false;
		}
		byte b2 = r[num3];
		byte b3 = r[num3 + 1];
		ushort num4 = 0;
		if ((b2 & 0x10) != 0)
		{
			num4 |= 0x4000;
		}
		if ((b2 & 0x20) != 0)
		{
			num4 |= 0x1000;
		}
		if ((b2 & 0x40) != 0)
		{
			num4 |= 0x2000;
		}
		if ((b2 & 0x80) != 0)
		{
			num4 |= 0x8000;
		}
		switch (b2 & 0xF)
		{
		case 0:
			num4 |= 1;
			break;
		case 1:
			num4 |= 9;
			break;
		case 2:
			num4 |= 8;
			break;
		case 3:
			num4 |= 0xA;
			break;
		case 4:
			num4 |= 2;
			break;
		case 5:
			num4 |= 6;
			break;
		case 6:
			num4 |= 4;
			break;
		case 7:
			num4 |= 5;
			break;
		}
		if ((b3 & 1) != 0)
		{
			num4 |= 0x100;
		}
		if ((b3 & 2) != 0)
		{
			num4 |= 0x200;
		}
		if ((b3 & 0x10) != 0)
		{
			num4 |= 0x20;
		}
		if ((b3 & 0x20) != 0)
		{
			num4 |= 0x10;
		}
		if ((b3 & 0x40) != 0)
		{
			num4 |= 0x40;
		}
		if ((b3 & 0x80) != 0)
		{
			num4 |= 0x80;
		}
		state.Buttons = num4;
		state.LeftTrigger = ((r[num2] != 0) ? r[num2] : ((byte)(((b3 & 4) != 0) ? 255u : 0u)));
		state.RightTrigger = ((r[num2 + 1] != 0) ? r[num2 + 1] : ((byte)(((b3 & 8) != 0) ? 255u : 0u)));
		state.ThumbLX = Axis(r[num], invert: false);
		state.ThumbLY = Axis(r[num + 1], invert: true);
		state.ThumbRX = Axis(r[num + 2], invert: false);
		state.ThumbRY = Axis(r[num + 3], invert: true);
		return true;
		IL_0073:
		return false;
		static short Axis(byte v, bool invert)
		{
			int num5 = (v - 128) * 257;
			if (invert)
			{
				num5 = -num5;
			}
			return (short)Math.Clamp(num5, -32768, 32767);
		}
	}

	private void Scan()
	{
		nextScan = DateTime.UtcNow + (Connected ? TimeSpan.FromSeconds(2L) : TimeSpan.FromSeconds(1L));
		if (!available)
		{
			return;
		}
		try
		{
			foreach (string path in EnumerateHidPaths())
			{
				if (notPads.Contains(path))
				{
					continue;
				}
				lock (padsLock)
				{
					if (pads.Exists((Pad p) => p.Alive && string.Equals(p.Path, path, StringComparison.OrdinalIgnoreCase)))
					{
						continue;
					}
				}
				TryOpen(path);
			}
		}
		catch (Exception ex) when ((ex is DllNotFoundException || ex is EntryPointNotFoundException) ? true : false)
		{
			available = false;
		}
		catch
		{
		}
	}

	private void TryOpen(string path)
	{
		using SafeFileHandle safeFileHandle = CreateFile(path, 0u, 3u, IntPtr.Zero, 3u, 0u, IntPtr.Zero);
		if (safeFileHandle.IsInvalid)
		{
			return;
		}
		HiddAttributes attributes = new HiddAttributes
		{
			Size = Marshal.SizeOf<HiddAttributes>()
		};
		if (!HidD_GetAttributes(safeFileHandle, ref attributes))
		{
			return;
		}
		if (attributes.VendorID != 1356 || (Array.IndexOf(DualSenseProducts, attributes.ProductID) < 0 && Array.IndexOf(DualShock4Products, attributes.ProductID) < 0))
		{
			notPads.Add(path);
		}
		else
		{
			if (!HidD_GetPreparsedData(safeFileHandle, out var preparsedData))
			{
				return;
			}
			HidpCaps capabilities;
			try
			{
				if (HidP_GetCaps(preparsedData, out capabilities) != 1114112)
				{
					return;
				}
			}
			finally
			{
				HidD_FreePreparsedData(preparsedData);
			}
			if (capabilities.UsagePage != 1 || (capabilities.Usage != 5 && capabilities.Usage != 4) || capabilities.InputReportByteLength < 10)
			{
				notPads.Add(path);
				return;
			}
			SafeFileHandle safeFileHandle2 = CreateFile(path, 2147483648u, 3u, IntPtr.Zero, 3u, 0u, IntPtr.Zero);
			if (safeFileHandle2.IsInvalid)
			{
				safeFileHandle2.Dispose();
				return;
			}
			Pad pad = new Pad
			{
				Path = path,
				Handle = safeFileHandle2,
				Product = attributes.ProductID,
				ReportLength = capabilities.InputReportByteLength
			};
			lock (padsLock)
			{
				pads.Add(pad);
			}
			Thread thread = new Thread(() =>
			{
				ReadLoop(pad);
			});
			thread.IsBackground = true;
			thread.Name = "PlayStation pad";
			thread.Start();
		}
	}

	private static void ReadLoop(Pad pad)
	{
		byte[] array = new byte[Math.Max(pad.ReportLength, 64)];
		try
		{
			uint read;
			while (pad.Alive && ReadFile(pad.Handle, array, (uint)pad.ReportLength, out read, IntPtr.Zero) && read != 0)
			{
				if (TryParse(pad.Product, pad.ReportLength, array.AsSpan(0, (int)read), out var state))
				{
					lock (pad.Lock)
					{
						pad.State = state;
					}
				}
			}
		}
		catch
		{
		}
		pad.Alive = false;
	}

	public void Dispose()
	{
		lock (padsLock)
		{
			foreach (Pad pad in pads)
			{
				pad.Alive = false;
				CancelIoEx(pad.Handle, IntPtr.Zero);
				pad.Handle.Dispose();
			}
			pads.Clear();
		}
	}

	private static IEnumerable<string> EnumerateHidPaths()
	{
		HidD_GetHidGuid(out var hidGuid);
		nint set = SetupDiGetClassDevs(ref hidGuid, IntPtr.Zero, IntPtr.Zero, 18u);
		if (set == IntPtr.Zero || set == new IntPtr(-1))
		{
			yield break;
		}
		try
		{
			uint index = 0u;
			while (true)
			{
				SpDeviceInterfaceData data = new SpDeviceInterfaceData
				{
					Size = Marshal.SizeOf<SpDeviceInterfaceData>()
				};
				if (!SetupDiEnumDeviceInterfaces(set, IntPtr.Zero, ref hidGuid, index, ref data))
				{
					break;
				}
				SetupDiGetDeviceInterfaceDetail(set, ref data, IntPtr.Zero, 0u, out var requiredSize, IntPtr.Zero);
				uint requiredSize2;
				if (requiredSize != 0)
				{
					nint detail = Marshal.AllocHGlobal((int)requiredSize);
					try
					{
						Marshal.WriteInt32(detail, (IntPtr.Size == 8) ? 8 : 6);
						if (SetupDiGetDeviceInterfaceDetail(set, ref data, detail, requiredSize, out requiredSize2, IntPtr.Zero))
						{
							string text = Marshal.PtrToStringUni(detail + 4);
							if (!string.IsNullOrEmpty(text))
							{
								yield return text;
							}
						}
					}
					finally
					{
						Marshal.FreeHGlobal(detail);
					}
				}
				requiredSize2 = index + 1;
				index = requiredSize2;
			}
		}
		finally
		{
			SetupDiDestroyDeviceInfoList(set);
		}
	}

	[DllImport("hid.dll")]
	private static extern void HidD_GetHidGuid(out Guid hidGuid);

	[DllImport("hid.dll", SetLastError = true)]
	private static extern bool HidD_GetAttributes(SafeFileHandle device, ref HiddAttributes attributes);

	[DllImport("hid.dll", SetLastError = true)]
	private static extern bool HidD_GetPreparsedData(SafeFileHandle device, out nint preparsedData);

	[DllImport("hid.dll")]
	private static extern bool HidD_FreePreparsedData(nint preparsedData);

	[DllImport("hid.dll")]
	private static extern int HidP_GetCaps(nint preparsedData, out HidpCaps capabilities);

	[DllImport("setupapi.dll", CharSet = CharSet.Unicode, SetLastError = true)]
	private static extern nint SetupDiGetClassDevs(ref Guid classGuid, nint enumerator, nint parent, uint flags);

	[DllImport("setupapi.dll", SetLastError = true)]
	private static extern bool SetupDiEnumDeviceInterfaces(nint set, nint deviceInfo, ref Guid classGuid, uint memberIndex, ref SpDeviceInterfaceData data);

	[DllImport("setupapi.dll", CharSet = CharSet.Unicode, SetLastError = true)]
	private static extern bool SetupDiGetDeviceInterfaceDetail(nint set, ref SpDeviceInterfaceData data, nint detail, uint detailSize, out uint requiredSize, nint deviceInfo);

	[DllImport("setupapi.dll", SetLastError = true)]
	private static extern bool SetupDiDestroyDeviceInfoList(nint set);

	[DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
	private static extern SafeFileHandle CreateFile(string fileName, uint access, uint share, nint security, uint creation, uint flags, nint template);

	[DllImport("kernel32.dll", SetLastError = true)]
	private static extern bool ReadFile(SafeFileHandle file, byte[] buffer, uint toRead, out uint read, nint overlapped);

	[DllImport("kernel32.dll", SetLastError = true)]
	private static extern bool CancelIoEx(SafeFileHandle file, nint overlapped);
}
