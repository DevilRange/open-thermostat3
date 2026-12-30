// Decompile every function into <outdir>/<region>.c and write <outdir>/index.tsv (address, bytes, name, callers, callees, strings).
import ghidra.app.script.GhidraScript;
import ghidra.app.decompiler.*;
import ghidra.program.model.listing.*;
import ghidra.program.model.symbol.*;
import java.io.*; import java.util.*; import java.util.concurrent.*;
public class DecompAll extends GhidraScript {
  public void run() throws Exception {
    File dir = new File(getScriptArgs()[0]); dir.mkdirs();
    List<Function> fs = new ArrayList<>(); for (Function f : currentProgram.getFunctionManager().getFunctions(true)) fs.add(f);
    int nt = 10; ExecutorService ex = Executors.newFixedThreadPool(nt);
    ConcurrentHashMap<Function,String> out = new ConcurrentHashMap<>(); ConcurrentLinkedQueue<Function> q = new ConcurrentLinkedQueue<>(fs);
    for (int i = 0; i < nt; i++) ex.submit(() -> { DecompInterface d = new DecompInterface(); d.openProgram(currentProgram); Function f;
      while ((f = q.poll()) != null) { try { DecompileResults r = d.decompileFunction(f, 40, monitor);
        out.put(f, r.decompileCompleted() ? r.getDecompiledFunction().getC() : "/* failed: " + r.getErrorMessage() + " */\n"); } catch (Throwable t) { out.put(f, "/* error " + t + " */\n"); } } d.dispose(); });
    ex.shutdown(); ex.awaitTermination(40, TimeUnit.MINUTES);
    PrintWriter idx = new PrintWriter(new File(dir, "index.tsv")); idx.println("address\tbytes\tname\tcallers\tcallees\tstrings");
    Map<String,PrintWriter> pw = new TreeMap<>();
    for (Function f : fs) { long a = f.getEntryPoint().getOffset(); String reg = String.format("%08x", a & ~0xffffL);
      PrintWriter w = pw.get(reg); if (w == null) { w = new PrintWriter(new File(dir, reg + ".c")); pw.put(reg, w); }
      w.println("// ==== " + f.getEntryPoint() + " " + f.getName() + " bytes=" + f.getBody().getNumAddresses()); w.println(out.getOrDefault(f, "/* missing */"));
      StringBuilder cr = new StringBuilder(), ce = new StringBuilder(), st = new StringBuilder(); int n = 0;
      for (Function c : f.getCallingFunctions(monitor)) if (n++ < 12) cr.append(c.getEntryPoint()).append(' ');
      n = 0; for (Function c : f.getCalledFunctions(monitor)) if (n++ < 40) ce.append(c.getEntryPoint()).append(' ');
      n = 0; InstructionIterator it = currentProgram.getListing().getInstructions(f.getBody(), true);
      while (it.hasNext() && n < 25) for (Reference r : it.next().getReferencesFrom()) { Data d = getDataAt(r.getToAddress());
        if (d != null && d.isPointer() && d.getValue() instanceof ghidra.program.model.address.Address) d = getDataAt((ghidra.program.model.address.Address) d.getValue());
        if (d != null && d.hasStringValue() && n++ < 25) st.append('"').append(String.valueOf(d.getValue()).replaceAll("\\s+", " ")).append("\" "); }
      idx.println(f.getEntryPoint() + "\t" + f.getBody().getNumAddresses() + "\t" + f.getName() + "\t" + cr + "\t" + ce + "\t" + st); }
    idx.close(); for (PrintWriter w : pw.values()) w.close(); println("DONE functions=" + fs.size());
  }
}
