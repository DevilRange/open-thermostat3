// Create functions at every aligned, still undefined windowed-ABI "entry a1, N" in executable memory: finds code only reached by pointer.
import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.*;
import ghidra.program.model.mem.*;
public class FindEntries extends GhidraScript {
  public void run() throws Exception {
    int made = 0;
    for (MemoryBlock b : currentProgram.getMemory().getBlocks()) { if (!b.isExecute() || !b.isInitialized()) continue;
      long n = b.getSize(); byte[] d = new byte[(int) n]; b.getBytes(b.getStart(), d);
      for (int i = (int) ((4 - (b.getStart().getOffset() & 3)) & 3); i + 3 < n; i += 4) {
        if ((d[i] & 0xff) != 0x36 || (d[i + 1] & 0x0f) != 1 || (d[i + 2] & 0xff) > 0x0f || (d[i + 1] & 0xff) + d[i + 2] < 0x21) continue;
        Address a = b.getStart().add(i);
        if (getInstructionContaining(a) != null || getFunctionContaining(a) != null) continue;
        if (disassemble(a) && getInstructionAt(a) != null && getInstructionAt(a).getMnemonicString().startsWith("entry") && createFunction(a, null) != null) made++; } }
    println("FindEntries created " + made); analyzeChanges(currentProgram);
  }
}
