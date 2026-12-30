// The first analysis marked snprintf (4211c9a4 in 3.0.0) as "does not return", which cut off every function that calls it.
// Args: <file with addresses of functions the analysis missed> <address of the wrongly marked function>...
// Clears the mark, disassembles behind each call, repairs the bodies and creates the missed functions. Then run DecompAll.java.
import ghidra.app.script.GhidraScript;
import ghidra.app.cmd.disassemble.DisassembleCommand;
import ghidra.app.cmd.function.CreateFunctionCmd;
import ghidra.program.model.address.*;
import ghidra.program.model.listing.*;
import ghidra.program.model.symbol.*;
import java.nio.file.*; import java.util.*;
public class FixNoReturn extends GhidraScript {
  public void run() throws Exception {
    String[] a = getScriptArgs(); int sites = 0; Set<Address> fix = new TreeSet<>();
    for (int i = 1; i < a.length; i++) { Function t = getFunctionAt(toAddr(a[i])); t.setNoReturn(false);
      List<Function> callers = new ArrayList<>(t.getCallingFunctions(monitor));
      for (Function c : callers) { fix.add(c.getEntryPoint()); InstructionIterator it = currentProgram.getListing().getInstructions(c.getBody(), true);
        List<Instruction> in = new ArrayList<>(); while (it.hasNext()) in.add(it.next());
        for (Instruction x : in) if (x.getFlowOverride() != FlowOverride.NONE) { x.setFlowOverride(FlowOverride.NONE); } } }
    // every instruction whose fall-through is not disassembled yet
    for (int round = 0; round < 40; round++) { int n = 0; InstructionIterator it = currentProgram.getListing().getInstructions(true);
      List<Address> todo = new ArrayList<>(); while (it.hasNext()) { Instruction x = it.next(); if (x.getFlowOverride() != FlowOverride.NONE && x.getFlowType().isCall()) continue;
        Address f = x.getFallThrough(); if (f != null && getInstructionAt(f) == null && getInstructionContaining(f) == null) todo.add(f); }
      for (Address f : todo) { DisassembleCommand d = new DisassembleCommand(f, null, true); if (d.applyTo(currentProgram, monitor)) n++; }
      sites += n; if (n == 0) break; }
    for (String s : Files.readAllLines(Paths.get(a[0]))) { Address ad = toAddr(s.trim()); if (getFunctionAt(ad) == null) { createFunction(ad, null); } }
    int changed = 0; List<Function> all = new ArrayList<>(); for (Function f : currentProgram.getFunctionManager().getFunctions(true)) all.add(f);
    for (Function f : all) { long b = f.getBody().getNumAddresses(); CreateFunctionCmd.fixupFunctionBody(currentProgram, f, monitor);
      if (f.getBody().getNumAddresses() != b) { changed++; println("BODY " + f.getEntryPoint() + " " + b + " -> " + f.getBody().getNumAddresses()); } }
    println("FIXED sites=" + sites + " bodies=" + changed);
  }
}
