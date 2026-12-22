using System;
using System.CodeDom.Compiler;
using System.Collections.Generic;
using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;

namespace RB2Launcher;

public sealed partial class GamepadInput
{
	private struct XInputGamepad
	{
		public ushort Buttons;

		public byte LeftTrigger;

		public byte RightTrigger;

		public short ThumbLX;

		public short ThumbLY;

		public short ThumbRX;

		public short ThumbRY;
	}

	private struct XInputState
	{
		public uint PacketNumber;

		public XInputGamepad Gamepad;
	}

	private const ushort DpadUp = 1;

	private const ushort DpadDown = 2;

	private const ushort DpadLeft = 4;

	private const ushort DpadRight = 8;

	private const ushort StartButton = 16;

	private const ushort BackButton = 32;

	private const ushort AButton = 4096;

	private const ushort BButton = 8192;

	private const ushort YButton = 32768;

	private const short StickThreshold = 16000;

	private static readonly TimeSpan InitialRepeat = TimeSpan.FromMilliseconds(380L, 0L);

	private static readonly TimeSpan Repeat = TimeSpan.FromMilliseconds(110L, 0L);

	private readonly Dictionary<GamepadCommand, DateTime> heldSince = new Dictionary<GamepadCommand, DateTime>();

	private readonly Dictionary<GamepadCommand, DateTime> lastFired = new Dictionary<GamepadCommand, DateTime>();

	private bool available = true;

	private int idlePolls;

	private uint connectedSlots;

	private readonly PlayStationPads playStation = new PlayStationPads();

	private readonly LinuxPads linuxPads = new LinuxPads();

	public const ushort LeftTriggerBit = 1024;

	public const ushort RightTriggerBit = 2048;

	private bool useLegacyLibrary;

	public bool Connected { get; private set; }

	public ushort HeldButtons { get; private set; }

	public static PadButton FirstButton(ushort bits)
	{
		(ushort, PadButton)[] array = new (ushort, PadButton)[16]
		{
			(4096, PadButton.A),
			(8192, PadButton.B),
			(16384, PadButton.X),
			(32768, PadButton.Y),
			(256, PadButton.LB),
			(512, PadButton.RB),
			(1024, PadButton.LT),
			(2048, PadButton.RT),
			(64, PadButton.LS),
			(128, PadButton.RS),
			(16, PadButton.Start),
			(32, PadButton.Back),
			(1, PadButton.DpadUp),
			(2, PadButton.DpadDown),
			(4, PadButton.DpadLeft),
			(8, PadButton.DpadRight)
		};
		for (int i = 0; i < array.Length; i++)
		{
			var (num, result) = array[i];
			if ((bits & num) != 0)
			{
				return result;
			}
		}
		return PadButton.A;
	}

	public IReadOnlyList<GamepadCommand> Poll()
	{
		List<GamepadCommand> list = new List<GamepadCommand>();
		bool flag = idlePolls++ % 60 == 0;
		if (!Connected && !flag)
		{
			return list;
		}
		HashSet<GamepadCommand> held = new HashSet<GamepadCommand>();
		bool any = false;
		ushort raw = 0;
		uint num = 0u;
		while (available && num < 4)
		{
			if ((connectedSlots & (uint)(1 << (int)num)) != 0 || flag)
			{
				uint num2;
				XInputState state;
				try
				{
					num2 = XInputGetState(num, out state);
				}
				catch (Exception) when (TryFallback())
				{
					break;
				}
				catch
				{
					available = false;
					break;
				}
				if (num2 != 0)
				{
					connectedSlots &= (uint)(~(1 << (int)num));
				}
				else
				{
					connectedSlots |= (uint)(1 << (int)num);
					XInputGamepad gamepad = state.Gamepad;
					Apply(gamepad.Buttons, gamepad.LeftTrigger, gamepad.RightTrigger, gamepad.ThumbLX, gamepad.ThumbLY);
				}
			}
			num++;
		}
		PadState padState = playStation.Read();
		bool connected = playStation.Connected;
		if (connected)
		{
			Apply(padState.Buttons, padState.LeftTrigger, padState.RightTrigger, padState.ThumbLX, padState.ThumbLY);
		}
		if (flag)
		{
			linuxPads.Scan();
		}
		foreach (PadState linux in linuxPads.Read())
		{
			Apply(linux.Buttons, linux.LeftTrigger, linux.RightTrigger, linux.ThumbLX, linux.ThumbLY);
		}
		Connected = (connectedSlots != 0) | connected | linuxPads.Connected;
		HeldButtons = raw;
		if (!any)
		{
			return list;
		}
		DateTime utcNow = DateTime.UtcNow;
		GamepadCommand[] values = Enum.GetValues<GamepadCommand>();
		foreach (GamepadCommand gamepadCommand in values)
		{
			DateTime value;
			if (!held.Contains(gamepadCommand))
			{
				heldSince.Remove(gamepadCommand);
				lastFired.Remove(gamepadCommand);
			}
			else if (!heldSince.TryGetValue(gamepadCommand, out value))
			{
				heldSince[gamepadCommand] = utcNow;
				lastFired[gamepadCommand] = utcNow;
				list.Add(gamepadCommand);
			}
			else if (gamepadCommand <= GamepadCommand.Right && utcNow - value >= InitialRepeat && utcNow - lastFired[gamepadCommand] >= Repeat)
			{
				lastFired[gamepadCommand] = utcNow;
				list.Add(gamepadCommand);
			}
		}
		return list;
		void Apply(ushort buttons, byte leftTrigger, byte rightTrigger, short thumbLX, short thumbLY)
		{
			any = true;
			raw |= (ushort)(buttons & -3073);
			if (leftTrigger > 30)
			{
				raw |= 1024;
			}
			if (rightTrigger > 30)
			{
				raw |= 2048;
			}
			if ((buttons & 0x100) != 0)
			{
				held.Add(GamepadCommand.TabLeft);
			}
			if ((buttons & 0x200) != 0)
			{
				held.Add(GamepadCommand.TabRight);
			}
			if ((buttons & 1) != 0 || thumbLY > 16000)
			{
				held.Add(GamepadCommand.Up);
			}
			if ((buttons & 2) != 0 || thumbLY < -16000)
			{
				held.Add(GamepadCommand.Down);
			}
			if ((buttons & 4) != 0 || thumbLX < -16000)
			{
				held.Add(GamepadCommand.Left);
			}
			if ((buttons & 8) != 0 || thumbLX > 16000)
			{
				held.Add(GamepadCommand.Right);
			}
			if ((buttons & 0x1000) != 0)
			{
				held.Add(GamepadCommand.Accept);
			}
			if ((buttons & 0x2000) != 0)
			{
				held.Add(GamepadCommand.Back);
			}
			if ((buttons & 0x10) != 0)
			{
				held.Add(GamepadCommand.Start);
			}
			if ((buttons & 0x8020) != 0)
			{
				held.Add(GamepadCommand.Info);
			}
		}
	}

	private bool TryFallback()
	{
		if (useLegacyLibrary)
		{
			return false;
		}
		useLegacyLibrary = true;
		return true;
	}

	private uint XInputGetState(uint slot, out XInputState state)
	{
		if (!useLegacyLibrary)
		{
			return XInputGetState14(slot, out state);
		}
		return XInputGetState910(slot, out state);
	}

	[LibraryImport("xinput1_4.dll", EntryPoint = "XInputGetState")]
	private static partial uint XInputGetState14(uint userIndex, out XInputState state);

	[LibraryImport("xinput9_1_0.dll", EntryPoint = "XInputGetState")]
	private static partial uint XInputGetState910(uint userIndex, out XInputState state);
}
