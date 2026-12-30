import ghidra.app.script.GhidraScript;
import ghidra.app.decompiler.*;
import ghidra.program.model.address.Address;
import ghidra.program.model.listing.Function;

// Decompile each function (by address) given as script args; print C to stdout.
public class Decomp extends GhidraScript {
    public void run() throws Exception {
        DecompInterface d = new DecompInterface();
        d.openProgram(currentProgram);
        for (String a : getScriptArgs()) {
            Address addr = currentProgram.getAddressFactory().getAddress(a);
            Function f = getFunctionContaining(addr);
            if (f == null) f = createFunction(addr, null);
            println("==== " + a + " -> " + (f == null ? "NO FUNC" : f.getName() + " @ " + f.getEntryPoint()));
            if (f == null) continue;
            DecompileResults r = d.decompileFunction(f, 60, monitor);
            if (r != null && r.decompileCompleted())
                println(r.getDecompiledFunction().getC());
            else
                println("  <decompile failed: " + (r == null ? "null" : r.getErrorMessage()) + ">");
        }
    }
}
