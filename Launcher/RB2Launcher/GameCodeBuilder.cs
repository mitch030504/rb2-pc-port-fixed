#nullable enable
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Linq;
using System.Threading;
using System.Threading.Tasks;
using RB2ModCore;

namespace RB2Launcher;

/// <summary>Builds the library with the game's translated code from the player's default.xex, with the compiler in the folder
/// compiler (made by Game/pack.sh). The library is the game itself, so no release has it.</summary>
public static class GameCodeBuilder
{
	private static readonly bool Windows = OperatingSystem.IsWindows();

	public static void Build(string root, byte[] xex, Action<string, double> report, CancellationToken cancel)
	{
		string compiler = Path.Combine(root, "compiler"), work = Path.Combine(root, "compiler-work"), bin = Path.Combine(compiler, "bin");
		if (!Directory.Exists(bin))
		{
			throw new InvalidOperationException("The folder compiler is missing from the port. Unpack the whole download again.");
		}
		if (Windows && !System.Runtime.InteropServices.NativeLibrary.TryLoad("MSVCP140_ATOMIC_WAIT.dll", out _))
		{
			throw new InvalidOperationException("Microsoft's Visual C++ runtime is missing or too old. Install it from https://aka.ms/vs/17/release/vc_redist.x64.exe and try again.");
		}
		DeleteWork(work);
		try
		{
			report("Translating the game's code…", 0.0);
			Directory.CreateDirectory(Path.Combine(work, "assets"));
			File.WriteAllBytes(Path.Combine(work, "assets", "default.xex"), xex);
			File.Copy(Path.Combine(compiler, "rb2_manifest.toml"), Path.Combine(work, "rb2_manifest.toml"));
			Run(root, work, Tool(bin, "rexglue"), ["codegen", "rb2_manifest.toml"], cancel);

			string generated = Path.Combine(work, "generated", "default");
			List<string> sources = [Path.Combine(compiler, "gamecode", "game_code.cpp"), Path.Combine(generated, "rb2_init.cpp"), .. Directory.GetFiles(generated, "rb2_recomp.*.cpp")];
			string[] flags = [.. Windows ? ["--target=x86_64-pc-windows-msvc"] : new[] { "--target=x86_64-unknown-linux-gnu", "-fPIC", "-fasynchronous-unwind-tables" },
				.. File.ReadAllText(Path.Combine(compiler, "flags.txt")).Split((char[]?)null, StringSplitOptions.RemoveEmptyEntries),
				"-I" + Path.Combine(compiler, "gamecode", "include"), "-isystem", Path.Combine(compiler, "include"), "-I" + generated];
			// One clang needs about 250 MB.
			int atOnce = (int)Math.Clamp(GC.GetGCMemoryInfo().TotalAvailableMemoryBytes / 2 / 400_000_000, 1, Environment.ProcessorCount);
			int done = 0;
			try
			{
				Parallel.ForEach(sources, new ParallelOptions { MaxDegreeOfParallelism = atOnce, CancellationToken = cancel }, (source, loop) =>
				{
					Run(root, work, Tool(bin, "clang"), ["--driver-mode=g++", .. flags, "-c", source, "-o", Path.GetFileName(source) + ".o"], cancel);
					int now = Interlocked.Increment(ref done);
					report($"Building the game for your computer… {now} of {sources.Count}", 0.05 + 0.92 * now / sources.Count);
				});
			}
			catch (AggregateException error)
			{
				throw error.InnerExceptions.FirstOrDefault(e => e is not OperationCanceledException) ?? new OperationCanceledException(cancel);
			}

			report("Finishing…", 0.97);
			string name = Path.GetFileName(NativeGame.Code(root)), made = Path.Combine(work, name);
			IEnumerable<string> objects = sources.Select(s => Path.GetFileName(s) + ".o");
			string[] libraries = ["rexkernel", "rexxam", "rexxbdm", "rexppc", "rexbase"];
			Run(root, work, Tool(bin, "lld"), Windows
				? ["-flavor", "link", "/dll", "/nodefaultlib", "/noentry", "/opt:ref", "/out:" + name, .. objects, .. libraries.Append("ucrt").Select(l => Path.Combine(compiler, "lib", l + ".lib"))]
				: ["-flavor", "gnu", "-shared", "-Bsymbolic", "-z", "now", "--eh-frame-hdr", "-o", name, .. objects, .. libraries.Select(l => Path.Combine(root, "lib" + l + ".so"))], cancel);
			File.Move(made, NativeGame.Code(root), overwrite: true);
			File.Copy(NativeGame.CompilerVersion(root), NativeGame.CodeVersion(root), overwrite: true);
		}
		finally
		{
			DeleteWork(work);
		}
	}

	private static string Tool(string bin, string name) => Path.Combine(bin, Windows ? name + ".exe" : name);

	private static void DeleteWork(string work)
	{
		try
		{
			if (Directory.Exists(work)) Directory.Delete(work, recursive: true);
		}
		catch (Exception error) when (error is IOException or UnauthorizedAccessException)
		{
			// Left over at worst; the next build starts by deleting it again.
		}
	}

	private static Process StartTool(ProcessStartInfo start)
	{
		try
		{
			return Process.Start(start)!;
		}
		catch (System.ComponentModel.Win32Exception error)
		{
			throw new InvalidOperationException($"{start.FileName} could not be started: {error.Message}", error);
		}
	}

	private static void Run(string root, string folder, string program, IEnumerable<string> arguments, CancellationToken cancel)
	{
		cancel.ThrowIfCancellationRequested();
		ProcessStartInfo start = new(program, arguments) { WorkingDirectory = folder, UseShellExecute = false, CreateNoWindow = true, RedirectStandardError = true, RedirectStandardOutput = true };
		// The tools share the program's libraries, which are in the port's folder.
		string search = Windows ? "PATH" : "LD_LIBRARY_PATH";
		start.Environment[search] = root + Path.PathSeparator + Path.GetDirectoryName(program) + Path.PathSeparator + Environment.GetEnvironmentVariable(search);
		using Process process = StartTool(start);
		using CancellationTokenRegistration stop = cancel.Register(() =>
		{
			try { process.Kill(entireProcessTree: true); } catch (InvalidOperationException) { }
		});
		Task<string> output = process.StandardOutput.ReadToEndAsync(), errors = process.StandardError.ReadToEndAsync();
		process.WaitForExit();
		cancel.ThrowIfCancellationRequested();
		if (process.ExitCode != 0)
		{
			string text = (errors.Result + "\n" + output.Result).Trim(), log = Path.Combine(root, "logs", "build.log");
			Directory.CreateDirectory(Path.GetDirectoryName(log)!);
			File.WriteAllText(log, program + "\n" + text + "\n");
			throw new InvalidOperationException($"The game could not be built: {Path.GetFileName(program)} stopped with code {process.ExitCode}. Details are in {log}");
		}
	}
}
