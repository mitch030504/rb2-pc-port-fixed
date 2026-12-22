using System;
using System.Globalization;
using System.Linq;
using System.Numerics;
using System.Security.Cryptography;

namespace RB2Launcher;

public static class P256Verifier
{
	private static class Sha256
	{
		private static readonly uint[] K = new uint[64]
		{
			1116352408u, 1899447441u, 3049323471u, 3921009573u, 961987163u, 1508970993u, 2453635748u, 2870763221u, 3624381080u, 310598401u,
			607225278u, 1426881987u, 1925078388u, 2162078206u, 2614888103u, 3248222580u, 3835390401u, 4022224774u, 264347078u, 604807628u,
			770255983u, 1249150122u, 1555081692u, 1996064986u, 2554220882u, 2821834349u, 2952996808u, 3210313671u, 3336571891u, 3584528711u,
			113926993u, 338241895u, 666307205u, 773529912u, 1294757372u, 1396182291u, 1695183700u, 1986661051u, 2177026350u, 2456956037u,
			2730485921u, 2820302411u, 3259730800u, 3345764771u, 3516065817u, 3600352804u, 4094571909u, 275423344u, 430227734u, 506948616u,
			659060556u, 883997877u, 958139571u, 1322822218u, 1537002063u, 1747873779u, 1955562222u, 2024104815u, 2227730452u, 2361852424u,
			2428436474u, 2756734187u, 3204031479u, 3329325298u
		};

		public static byte[] Hash(byte[] data)
		{
			uint[] array = new uint[8] { 1779033703u, 3144134277u, 1013904242u, 2773480762u, 1359893119u, 2600822924u, 528734635u, 1541459225u };
			int num = data.Length;
			byte[] array2 = new byte[(num + 9 + 63) / 64 * 64];
			data.CopyTo(array2, 0);
			array2[num] = 128;
			ulong num2 = (ulong)num * 8uL;
			for (int i = 0; i < 8; i++)
			{
				array2[^(i + 1)] = (byte)(num2 >> 8 * i);
			}
			uint[] array3 = new uint[64];
			for (int j = 0; j < array2.Length; j += 64)
			{
				for (int k = 0; k < 16; k++)
				{
					array3[k] = (uint)((array2[j + k * 4] << 24) | (array2[j + k * 4 + 1] << 16) | (array2[j + k * 4 + 2] << 8) | array2[j + k * 4 + 3]);
				}
				for (int l = 16; l < 64; l++)
				{
					uint num3 = uint.RotateRight(array3[l - 15], 7) ^ uint.RotateRight(array3[l - 15], 18) ^ (array3[l - 15] >> 3);
					uint num4 = uint.RotateRight(array3[l - 2], 17) ^ uint.RotateRight(array3[l - 2], 19) ^ (array3[l - 2] >> 10);
					array3[l] = array3[l - 16] + num3 + array3[l - 7] + num4;
				}
				uint num5 = array[0];
				uint num6 = array[1];
				uint num7 = array[2];
				uint num8 = array[3];
				uint num9 = array[4];
				uint num10 = array[5];
				uint num11 = array[6];
				uint num12 = array[7];
				for (int m = 0; m < 64; m++)
				{
					uint num13 = uint.RotateRight(num9, 6) ^ uint.RotateRight(num9, 11) ^ uint.RotateRight(num9, 25);
					uint num14 = num12 + num13 + ((num9 & num10) ^ (~num9 & num11)) + K[m] + array3[m];
					uint num15 = (uint.RotateRight(num5, 2) ^ uint.RotateRight(num5, 13) ^ uint.RotateRight(num5, 22)) + ((num5 & num6) ^ (num5 & num7) ^ (num6 & num7));
					num12 = num11;
					num11 = num10;
					num10 = num9;
					num9 = num8 + num14;
					num8 = num7;
					num7 = num6;
					num6 = num5;
					num5 = num14 + num15;
				}
				array[0] += num5;
				array[1] += num6;
				array[2] += num7;
				array[3] += num8;
				array[4] += num9;
				array[5] += num10;
				array[6] += num11;
				array[7] += num12;
			}
			byte[] array4 = new byte[32];
			for (int n = 0; n < 8; n++)
			{
				array4[n * 4] = (byte)(array[n] >> 24);
				array4[n * 4 + 1] = (byte)(array[n] >> 16);
				array4[n * 4 + 2] = (byte)(array[n] >> 8);
				array4[n * 4 + 3] = (byte)array[n];
			}
			return array4;
		}

		public static bool MatchesSystem(byte[] data)
		{
			return Hash(data).AsSpan().SequenceEqual(SHA256.HashData(data));
		}
	}

	private static readonly BigInteger P = Hex("FFFFFFFF00000001000000000000000000000000FFFFFFFFFFFFFFFFFFFFFFFF");

	private static readonly BigInteger A = P - 3;

	private static readonly BigInteger B = Hex("5AC635D8AA3A93E7B3EBBD55769886BC651D06B0CC53B0F63BCE3C3E27D2604B");

	private static readonly BigInteger N = Hex("FFFFFFFF00000000FFFFFFFFFFFFFFFFBCE6FAADA7179E84F3B9CAC2FC632551");

	private static readonly (BigInteger X, BigInteger Y) G = (X: Hex("6B17D1F2E12C4247F8BCE6E563A440F277037D812DEB33A0F4A13945D898C296"), Y: Hex("4FE342E2FE1A7F9B8EE7EB4A7C0F9E162BCE33576B315ECECBB6406837BF51F5"));

	public static bool Verify(string publicKeyPem, byte[] data, byte[] signature)
	{
		if (signature.Length != 64)
		{
			return false;
		}
		(BigInteger, BigInteger)? tuple = PublicPoint(publicKeyPem);
		if (tuple.HasValue)
		{
			(BigInteger, BigInteger) valueOrDefault = tuple.GetValueOrDefault();
			if (OnCurve(valueOrDefault))
			{
				BigInteger bigInteger = Unsigned(signature.AsSpan(0, 32));
				BigInteger bigInteger2 = Unsigned(signature.AsSpan(32, 32));
				if (bigInteger <= 0L || bigInteger >= N || bigInteger2 <= 0L || bigInteger2 >= N)
				{
					return false;
				}
				BigInteger bigInteger3 = Unsigned(SHA256Managed(data));
				BigInteger bigInteger4 = BigInteger.ModPow(bigInteger2, N - 2, N);
				BigInteger scalar = bigInteger3 * bigInteger4 % N;
				BigInteger scalar2 = bigInteger * bigInteger4 % N;
				(BigInteger, BigInteger)? tuple2 = Add(Multiply(G, scalar), Multiply(valueOrDefault, scalar2));
				if (tuple2.HasValue)
				{
					return tuple2.GetValueOrDefault().Item1 % N == bigInteger;
				}
				return false;
			}
		}
		return false;
	}

	private static byte[] SHA256Managed(byte[] data)
	{
		try
		{
			return SHA256.HashData(data);
		}
		catch (Exception ex) when ((ex is CryptographicException || ex is PlatformNotSupportedException) ? true : false)
		{
			return Sha256.Hash(data);
		}
	}

	private static (BigInteger X, BigInteger Y)? PublicPoint(string pem)
	{
		string s = string.Concat(from l in pem.Split('\n')
			select l.Trim() into l
			where l.Length > 0 && !l.StartsWith("-----", StringComparison.Ordinal)
			select l);
		byte[] array;
		try
		{
			array = Convert.FromBase64String(s);
		}
		catch (FormatException)
		{
			return null;
		}
		if (array.Length < 65 || array[^65] != 4)
		{
			return null;
		}
		return (Unsigned(array.AsSpan(array.Length - 64, 32)), Unsigned(array.AsSpan(array.Length - 32, 32)));
	}

	private static bool OnCurve((BigInteger X, BigInteger Y) q)
	{
		if (q.X >= 0L && q.X < P && q.Y >= 0L && q.Y < P)
		{
			return Mod(q.Y * q.Y - (q.X * q.X * q.X + A * q.X + B)) == 0L;
		}
		return false;
	}

	private static BigInteger Mod(BigInteger value)
	{
		BigInteger bigInteger = value % P;
		if (bigInteger.Sign >= 0)
		{
			return bigInteger;
		}
		return bigInteger + P;
	}

	private static BigInteger Inverse(BigInteger value)
	{
		return BigInteger.ModPow(Mod(value), P - 2, P);
	}

	private static (BigInteger X, BigInteger Y)? Add((BigInteger X, BigInteger Y)? first, (BigInteger X, BigInteger Y)? second)
	{
		if (first.HasValue)
		{
			(BigInteger, BigInteger) valueOrDefault = first.GetValueOrDefault();
			if (second.HasValue)
			{
				(BigInteger, BigInteger) valueOrDefault2 = second.GetValueOrDefault();
				BigInteger value;
				if (valueOrDefault.Item1 == valueOrDefault2.Item1)
				{
					if (Mod(valueOrDefault.Item2 + valueOrDefault2.Item2) == 0L)
					{
						return null;
					}
					value = Mod(3 * valueOrDefault.Item1 * valueOrDefault.Item1 + A) * Inverse(2 * valueOrDefault.Item2);
				}
				else
				{
					value = Mod(valueOrDefault2.Item2 - valueOrDefault.Item2) * Inverse(valueOrDefault2.Item1 - valueOrDefault.Item1);
				}
				value = Mod(value);
				BigInteger bigInteger = Mod(value * value - valueOrDefault.Item1 - valueOrDefault2.Item1);
				return (bigInteger, Mod(value * (valueOrDefault.Item1 - bigInteger) - valueOrDefault.Item2));
			}
			return first;
		}
		return second;
	}

	private static (BigInteger X, BigInteger Y)? Multiply((BigInteger X, BigInteger Y) point, BigInteger scalar)
	{
		(BigInteger, BigInteger)? tuple = null;
		(BigInteger, BigInteger)? tuple2 = point;
		while (scalar > 0L)
		{
			if (!scalar.IsEven)
			{
				tuple = Add(tuple, tuple2);
			}
			tuple2 = Add(tuple2, tuple2);
			scalar >>= 1;
		}
		return tuple;
	}

	private static BigInteger Unsigned(ReadOnlySpan<byte> bigEndian)
	{
		return new BigInteger(bigEndian, isUnsigned: true, isBigEndian: true);
	}

	private static BigInteger Hex(string hex)
	{
		return BigInteger.Parse("0" + hex, NumberStyles.HexNumber);
	}

	public static bool HashSelfCheck()
	{
		int[] array = new int[9] { 0, 1, 55, 56, 63, 64, 65, 1000, 4096 };
		foreach (int num in array)
		{
			byte[] array2 = new byte[num];
			for (int j = 0; j < num; j++)
			{
				array2[j] = (byte)(j * 31 + 7);
			}
			if (!Sha256.MatchesSystem(array2))
			{
				return false;
			}
		}
		return true;
	}
}
