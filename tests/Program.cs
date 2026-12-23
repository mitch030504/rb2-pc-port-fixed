extern alias core;
using System.Diagnostics;
using RB2Launcher;
using core::RB2ModCore;
using Shell = core::RB2ModCore.HostShell;

// Linux checks for the parts added to the recovered source. Run with: dotnet run --project tests
string temp = Directory.CreateTempSubdirectory("rb2 linux tests").FullName;
try
{
    // Starting the game: the path stays one argument even with spaces.
    string log = Path.Combine(temp, "log"), runner = Path.Combine(temp, "runner");
    File.WriteAllText(runner, $"#!/bin/sh\nprintf '%s\\n' \"$#\" \"$1\" \"$PWD\" > '{log}'\n");
    File.SetUnixFileMode(runner, UnixFileMode.UserRead | UnixFileMode.UserWrite | UnixFileMode.UserExecute);
    Environment.SetEnvironmentVariable("RB2_RUNNER", runner);
    string exe = Path.Combine(temp, "Raging Blast 2.exe");
    using (Process p = Process.Start(Shell.WindowsProgram(exe, temp))!) p.WaitForExit();
    Check(File.ReadAllLines(log).SequenceEqual(["1", exe, temp]), "game started through the runner");

    // A Wine process is recognised by its Windows command line, and the Mod Manager is not mistaken for the game.
    string name = "Test " + Guid.NewGuid().ToString("N") + ".exe";
    Check(!Shell.RunsUnderWine(name), "not running before it starts");
    using (Process p = Process.Start("bash", ["-c", $"exec -a 'Z:\\games\\{name}' sleep 20"]))
    {
        SpinWait.SpinUntil(() => Shell.RunsUnderWine(name), 3000);
        Check(Shell.RunsUnderWine(name), "running game detected");
        Check(!Shell.RunsUnderWine(name[5..]), "partial name ignored");
        p.Kill(); p.WaitForExit();
    }
    Check(!Shell.RunsUnderWine(name), "not running after it ends");

    Check(Shell.QuoteExec("/a b/$x%") == "\"/a b/\\\\$x%%\"", "desktop entry quoting");
    var newer = new LauncherUpdate(new Version(99, 0, 0), "x.exe", "00");
    Check(!UpdateService.LauncherIsOld(new UpdateManifest(newer, null, null)), "a native build is never replaced");

    // A protected mod: magic, version, then two blobs (length, bytes); only its header is readable.
    var json = "{\"format\":\"rb2mod\",\"name\":\"X\",\"packages\":[{\"folder\":\"150_X\"}]}"u8.ToArray();
    var mod = Path.Combine(temp, "x.rb2mod");
    File.WriteAllBytes(mod, [.. "RB2MSEAL"u8, 1, .. BitConverter.GetBytes(json.Length), .. json, 0, 0, 0, 0]);
    var game = Directory.CreateDirectory(Path.Combine(temp, "game")).FullName;
    var info = Rb2ModFile.Read(mod);
    ModActions.Plan(ModLibrary.Scan(new GameInstall(game)), info);
    File.WriteAllText(Path.Combine(game, OperatingSystem.IsWindows() ? "rb2.exe" : "rb2"), "");
    try { ModActions.Plan(ModLibrary.Scan(new GameInstall(game)), info); Check(false, "protected mod refused"); }
    catch (InvalidDataException) { Check(true, "a protected mod is refused by the native game only"); }

    var xbox = new LinuxPads.Pad(sony: false); var ds = new LinuxPads.Pad(sony: true);
    xbox.SetRange(1, -32768, 32767); ds.SetRange(1, 0, 255);
    xbox.Handle(1, 0x133, 1); ds.Handle(1, 0x133, 1);
    Check(xbox.State.Buttons == 0x4000 && ds.State.Buttons == 0x8000, "X and Triangle told apart");
    xbox.Handle(1, 0x133, 0); xbox.Handle(3, 17, -1);
    Check(xbox.State.Buttons == 1, "d-pad up, X released");
    xbox.Handle(3, 1, -32768); ds.Handle(3, 1, 0);
    Check(xbox.State.ThumbLY == 32767 && ds.State.ThumbLY == 32767, "stick up is positive in both ranges");
    ds.Handle(3, 1, 128);
    Check(Math.Abs((int)ds.State.ThumbLY) < 300, "a centred stick rests near zero");
    ds.Handle(3, 5, 255);
    Check(ds.State.RightTrigger == 255, "right trigger");
    if (args is ["--virtual-pad"])
    {
        var input = new GamepadInput(); var seen = new List<GamepadCommand>(); var clock = Stopwatch.StartNew();
        while (clock.ElapsedMilliseconds < 9000) { seen.AddRange(input.Poll()); Thread.Sleep(16); }
        Console.WriteLine("commands: " + string.Join(" ", seen) + " | connected at end: " + input.Connected);
        Check(seen.SequenceEqual([GamepadCommand.Accept, GamepadCommand.Down, GamepadCommand.TabRight, GamepadCommand.Up]) && !input.Connected, "virtual controller, then unplugged");
    }
    Console.WriteLine("PASS");
    return 0;
}
finally { Directory.Delete(temp, true); }

static void Check(bool ok, string what) { if (!ok) throw new Exception("FAILED: " + what); Console.WriteLine("ok   " + what); }
