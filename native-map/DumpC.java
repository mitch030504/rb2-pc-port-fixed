import ghidra.app.script.GhidraScript;
import ghidra.app.decompiler.*;
import ghidra.program.model.listing.*;
import java.io.*;
public class DumpC extends GhidraScript {
  public void run() throws Exception {
    DecompInterface d = new DecompInterface(); d.openProgram(currentProgram);
    int ok=0, bad=0;
    try (PrintWriter w = new PrintWriter(getScriptArgs()[0])) {
      for (Function f : currentProgram.getFunctionManager().getFunctions(true)) {
        if (f.isThunk() || f.isExternal()) continue;
        DecompileResults r = d.decompileFunction(f, 60, monitor);
        if (r.decompileCompleted()) { ok++; w.println("// " + f.getEntryPoint() + " " + f.getName(true)); w.println(r.getDecompiledFunction().getC()); }
        else { bad++; w.println("// FAILED " + f.getEntryPoint() + " " + r.getErrorMessage()); }
      }
    }
    println("DUMP ok=" + ok + " failed=" + bad);
  }
}
