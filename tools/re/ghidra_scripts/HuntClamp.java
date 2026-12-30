import ghidra.app.script.GhidraScript;
import ghidra.app.decompiler.*;
import ghidra.program.model.listing.Function;
import ghidra.program.model.listing.FunctionIterator;

// Scan all functions; print those whose decompiled C mentions 10.0 near a
// comparison/clamp AND also references the float config fields (Ki/integral).
// Goal: isolate the PID anti-windup clamp from pure display sanitizers.
public class HuntClamp extends GhidraScript {
    public void run() throws Exception {
        DecompInterface d = new DecompInterface();
        DecompileOptions opts = new DecompileOptions();
        d.setOptions(opts);
        d.openProgram(currentProgram);
        FunctionIterator fit = currentProgram.getFunctionManager().getFunctions(true);
        int scanned = 0, hit = 0;
        while (fit.hasNext() && !monitor.isCancelled()) {
            Function f = fit.next();
            scanned++;
            DecompileResults r = d.decompileFunction(f, 30, monitor);
            if (r == null || !r.decompileCompleted()) continue;
            String c = r.getDecompiledFunction().getC();
            boolean has10 = c.contains("10.0");
            if (!has10) continue;
            boolean clampish = c.contains("< 10.0") || c.contains("<= 10.0")
                    || c.contains("10.0 <") || c.contains("= 10.0;") || c.contains("? ") ;
            // writes through a pointer (member/global), not just stack locals
            boolean ptrWrite = c.matches("(?s).*\\*\\(float \\*\\)\\([^)]*\\) = .*")
                    || c.contains("] = ") ;
            if (clampish && ptrWrite) {
                hit++;
                println("##### " + f.getName() + " @ " + f.getEntryPoint()
                        + " size=" + f.getBody().getNumAddresses());
                for (String ln : c.split("\n")) {
                    if (ln.contains("10.0") || ln.contains("80.0")
                        || ln.contains("integral") || ln.contains("= 35"))
                        println("    " + ln.trim());
                }
            }
        }
        println("=== scanned " + scanned + " funcs, " + hit + " candidates ===");
    }
}
